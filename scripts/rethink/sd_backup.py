#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Safe SD-card backup, SHA-256 verification, dual-firmware staging, and restore CLI.

Protects an existing Deluge SD card when testing the experimental DDD baseline firmware:
- `backup`: copies all SD card files with a verified SHA-256 manifest.
- `verify`: confirms every original user file outside `/DELUGE_DDD/` is byte-identical.
- `stage`: places rollback + experimental firmware copies under `/DELUGE_DDD/` (no auto-flash).
- `restore`: verifies backup integrity first, then restores all files onto the SD card.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys


MANIFEST_NAME = "manifest.sha256.json"
FILES_DIR = "files"
SANDBOX_DIR_UPPER = "DELUGE_DDD"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def iter_relative_files(root: Path) -> list[str]:
    out: list[str] = []
    for p in sorted(root.rglob("*")):
        if p.is_file():
            out.append(p.relative_to(root).as_posix())
    return out


def is_sandbox_rel(rel: str) -> bool:
    first = rel.split("/", 1)[0].upper()
    return first == SANDBOX_DIR_UPPER


def backup_sd(sd_root: Path, dest_dir: Path, force: bool = False) -> dict:
    if not sd_root.is_dir():
        raise ValueError(f"SD root does not exist or is not a directory: {sd_root}")
    if dest_dir.exists() and any(dest_dir.iterdir()):
        if not force:
            raise ValueError(f"Backup destination is non-empty (pass --force to overwrite): {dest_dir}")
        shutil.rmtree(dest_dir)

    files_root = dest_dir / FILES_DIR
    files_root.mkdir(parents=True, exist_ok=True)

    entries: dict[str, dict] = {}
    for rel in iter_relative_files(sd_root):
        src = sd_root / rel
        dst = files_root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        src_hash = sha256_file(src)
        dst_hash = sha256_file(dst)
        if src_hash != dst_hash:
            raise RuntimeError(f"Backup copy hash mismatch for {rel}")
        entries[rel] = {"size": src.stat().st_size, "sha256": src_hash}

    manifest = {
        "schema_version": 1,
        "file_count": len(entries),
        "total_bytes": sum(e["size"] for e in entries.values()),
        "files": entries,
    }
    (dest_dir / MANIFEST_NAME).write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def verify_sd_against_backup(sd_root: Path, backup_dir: Path) -> dict:
    manifest_path = backup_dir / MANIFEST_NAME
    if not manifest_path.is_file():
        raise ValueError(f"Missing manifest: {manifest_path}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    expected: dict[str, dict] = manifest["files"]

    missing_user: list[str] = []
    modified_user: list[str] = []
    extra_outside_sandbox: list[str] = []
    sandbox_files: list[str] = []

    current_files = set(iter_relative_files(sd_root))
    for rel, meta in expected.items():
        if is_sandbox_rel(rel):
            continue
        cur = sd_root / rel
        if not cur.is_file():
            missing_user.append(rel)
        elif sha256_file(cur) != meta["sha256"]:
            modified_user.append(rel)

    for rel in sorted(current_files):
        if is_sandbox_rel(rel):
            sandbox_files.append(rel)
        elif rel not in expected:
            extra_outside_sandbox.append(rel)

    ok = not missing_user and not modified_user and not extra_outside_sandbox
    return {
        "ok": ok,
        "missing_user_files": missing_user,
        "modified_user_files": modified_user,
        "extra_files_outside_sandbox": extra_outside_sandbox,
        "sandbox_files": sandbox_files,
    }


def stage_firmware(
    sd_root: Path,
    experimental_bin: Path,
    original_bin: Path,
    backup_dir: Path | None = None,
) -> dict:
    if not sd_root.is_dir():
        raise ValueError(f"SD root missing: {sd_root}")
    if not experimental_bin.is_file():
        raise ValueError(f"Experimental firmware binary missing: {experimental_bin}")
    if not original_bin.is_file():
        raise ValueError(f"Original rollback firmware binary missing: {original_bin}")
    if backup_dir is not None:
        v = verify_sd_against_backup(sd_root, backup_dir)
        if not v["ok"]:
            raise RuntimeError(f"SD card does not match verified backup: {v}")

    rollback_dir = sd_root / SANDBOX_DIR_UPPER / "ROLLBACK"
    staging_dir = sd_root / SANDBOX_DIR_UPPER / "STAGING"
    for subdir in ("SONGS", "SYNTHS", "KITS", "LOGS"):
        (sd_root / SANDBOX_DIR_UPPER / subdir).mkdir(parents=True, exist_ok=True)
    rollback_dir.mkdir(parents=True, exist_ok=True)
    staging_dir.mkdir(parents=True, exist_ok=True)

    dst_orig = rollback_dir / original_bin.name
    dst_exp = staging_dir / experimental_bin.name
    shutil.copy2(original_bin, dst_orig)
    shutil.copy2(experimental_bin, dst_exp)

    receipt = {
        "rollback_path": dst_orig.relative_to(sd_root).as_posix(),
        "rollback_sha256": sha256_file(dst_orig),
        "experimental_path": dst_exp.relative_to(sd_root).as_posix(),
        "experimental_sha256": sha256_file(dst_exp),
        "note": "Staged strictly under /DELUGE_DDD/. Copy chosen .bin to SD root manually and Shift-boot to flash.",
    }
    (staging_dir / "stage-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return receipt


def restore_sd(sd_root: Path, backup_dir: Path, remove_sandbox: bool = False) -> dict:
    manifest_path = backup_dir / MANIFEST_NAME
    files_root = backup_dir / FILES_DIR
    if not manifest_path.is_file() or not files_root.is_dir():
        raise ValueError(f"Invalid backup directory: {backup_dir}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    expected: dict[str, dict] = manifest["files"]

    # Pre-verify entire backup integrity before mutating SD card.
    for rel, meta in expected.items():
        src = files_root / rel
        if not src.is_file() or sha256_file(src) != meta["sha256"]:
            raise RuntimeError(f"Backup integrity check failed for {rel}; restore aborted")

    sd_root.mkdir(parents=True, exist_ok=True)
    if remove_sandbox:
        sandbox_path = sd_root / SANDBOX_DIR_UPPER
        if sandbox_path.exists():
            shutil.rmtree(sandbox_path)

    restored = 0
    for rel, meta in expected.items():
        src = files_root / rel
        dst = sd_root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        if sha256_file(dst) != meta["sha256"]:
            raise RuntimeError(f"Restored file hash mismatch for {rel}")
        restored += 1

    return {"restored_files": restored, "removed_sandbox": remove_sandbox}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Safe Deluge SD backup/verify/stage/restore tool")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_bak = sub.add_parser("backup", help="Backup SD card with SHA-256 verification")
    p_bak.add_argument("--sd", required=True, type=Path)
    p_bak.add_argument("--dest", required=True, type=Path)
    p_bak.add_argument("--force", action="store_true")

    p_ver = sub.add_parser("verify", help="Verify user SD files remain untouched against backup")
    p_ver.add_argument("--sd", required=True, type=Path)
    p_ver.add_argument("--backup", required=True, type=Path)

    p_stg = sub.add_parser("stage", help="Stage experimental + rollback firmware strictly under /DELUGE_DDD/")
    p_stg.add_argument("--sd", required=True, type=Path)
    p_stg.add_argument("--experimental-bin", required=True, type=Path)
    p_stg.add_argument("--original-bin", required=True, type=Path)
    p_stg.add_argument("--backup", type=Path, default=None)

    p_res = sub.add_parser("restore", help="Restore SD card from verified backup")
    p_res.add_argument("--sd", required=True, type=Path)
    p_res.add_argument("--backup", required=True, type=Path)
    p_res.add_argument("--remove-sandbox", action="store_true")
    p_res.add_argument("--confirm-restore", action="store_true")

    args = parser.parse_args(argv)
    try:
        if args.cmd == "backup":
            res = backup_sd(args.sd, args.dest, force=args.force)
            print(json.dumps(res, indent=2))
            return 0
        if args.cmd == "verify":
            res = verify_sd_against_backup(args.sd, args.backup)
            print(json.dumps(res, indent=2))
            return 0 if res["ok"] else 2
        if args.cmd == "stage":
            res = stage_firmware(args.sd, args.experimental_bin, args.original_bin, args.backup)
            print(json.dumps(res, indent=2))
            return 0
        if args.cmd == "restore":
            if not args.confirm_restore:
                print("Refusing restore without --confirm-restore", file=sys.stderr)
                return 2
            res = restore_sd(args.sd, args.backup, remove_sandbox=args.remove_sandbox)
            print(json.dumps(res, indent=2))
            return 0
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 1


if __name__ == "__main__":
    sys.exit(main())
