#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Interactive PC Deluge OLED (128x48) + 16x8 RGB Pad Simulator & SD-Safe Song Auditioner.

Zero external dependencies (Python 3 stdlib only).
Reads /SONGS/*.XML strictly READ-ONLY from a local SD backup directory and confines any
sandboxed test saves strictly under /DELUGE_DDD/SONGS/. Optionally delegates exact C++23
Layer 3 WAV rendering to a compiled `CoreSongAudition` binary if provided via --audition-bin.
"""

from __future__ import annotations

import argparse
import html
import json
import os
import posixpath
import subprocess
import tempfile
import urllib.parse
import xml.etree.ElementTree as ET
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from typing import Any


SANDBOX_PREFIX = "/DELUGE_DDD"


def safe_normalize_sd_path(raw: str) -> str:
    cleaned = raw.replace("\\", "/")
    parts = [p for p in cleaned.split("/") if p]
    if not parts or any(p in (".", "..") for p in parts):
        raise ValueError(f"Invalid or traversal SD path: {raw!r}")
    return "/" + "/".join(parts)


def is_inside_sandbox(norm_path: str) -> bool:
    upper = norm_path.upper()
    return upper.startswith(SANDBOX_PREFIX + "/") and len(upper) > len(SANDBOX_PREFIX) + 1


def resolve_icase(sd_root: Path, norm_path: str) -> Path | None:
    cur = sd_root.resolve()
    for seg in norm_path.strip("/").split("/"):
        direct = cur / seg
        if direct.exists():
            cur = direct
            continue
        if not cur.is_dir():
            return None
        match = None
        for child in cur.iterdir():
            if child.name.upper() == seg.upper():
                match = child
                break
        if match is None:
            return None
        cur = match
    return cur if cur.exists() else None


def list_sd_songs(sd_root: Path) -> list[str]:
    songs_dir = resolve_icase(sd_root, "/SONGS")
    if not songs_dir or not songs_dir.is_dir():
        return []
    found: list[str] = []
    root_resolved = sd_root.resolve()
    for path in sorted(songs_dir.rglob("*")):
        if path.is_file() and path.suffix.upper() == ".XML":
            rel = path.resolve().relative_to(root_resolved).as_posix()
            found.append("/" + rel)
    return found


def summarize_song_xml(xml_text: str, song_path: str) -> dict[str, Any]:
    root = ET.fromstring(xml_text)
    if root.tag != "song":
        raise ValueError("Root XML tag is not <song>")
    fw = root.attrib.get("firmwareVersion", "unknown")
    tptt_raw = root.attrib.get("timePerTimerTick")
    bpm = 120
    if tptt_raw and tptt_raw.isdigit() and int(tptt_raw) > 0:
        tptt = int(tptt_raw)
        bpm = max(20, min(300, round((44100 * 60) / (tptt * 24))))

    tracks: list[dict[str, Any]] = []
    instruments = root.find("instruments")
    if instruments is not None:
        for child in instruments:
            if child.tag == "sound":
                osc1 = child.find("osc1")
                osc_type = osc1.attrib.get("type", "saw") if osc1 is not None else "saw"
                mode = child.attrib.get("mode", "subtractive")
                tracks.append({
                    "kind": "Synth",
                    "name": child.attrib.get("name", f"Synth{len(tracks)+1}"),
                    "engine": "FM" if (mode.lower() == "fm" or osc_type.lower() == "fm") else osc_type,
                })
            elif child.tag == "kit":
                tracks.append({
                    "kind": "Kit",
                    "name": child.attrib.get("name", f"Kit{len(tracks)+1}"),
                    "engine": "Sample/Kit",
                })

    sections: list[int] = []
    sec_node = root.find("sections")
    if sec_node is not None:
        for sec in sec_node.findall("section"):
            if "id" in sec.attrib and sec.attrib["id"].isdigit():
                sections.append(int(sec.attrib["id"]))

    # Extract grid note preview (16 columns x 8 rows) from first clip for OLED/pad display.
    grid = [[0 for _ in range(16)] for _ in range(8)]
    clips_node = root.find("sessionClips")
    clip_count = 0
    if clips_node is not None:
        clips = clips_node.findall("instrumentClip")
        clip_count = len(clips)
        if clips:
            c0 = clips[0]
            length = max(1, int(c0.attrib.get("length", "16")))
            note_rows = c0.find("noteRows")
            if note_rows is not None:
                for row_idx, nr in enumerate(note_rows.findall("noteRow")[:8]):
                    hex_str = nr.attrib.get("noteDataWithLift", "")
                    if hex_str.lower().startswith("0x"):
                        payload = hex_str[2:]
                        for i in range(0, len(payload) - 21, 22):
                            pos = int(payload[i : i + 8], 16)
                            col = min(15, (pos * 16) // length)
                            grid[7 - row_idx][col] = 1

    return {
        "path": song_path,
        "firmwareVersion": fw,
        "bpm": bpm,
        "tracks": tracks,
        "sections": sections or [0],
        "clipCount": clip_count,
        "grid": grid,
    }


def save_copy_on_write(sd_root: Path, requested_path: str, content: str) -> str:
    norm = safe_normalize_sd_path(requested_path)
    target_norm = norm if is_inside_sandbox(norm) else (SANDBOX_PREFIX + norm)
    if not is_inside_sandbox(target_norm):
        raise ValueError("Refused write outside /DELUGE_DDD/")
    target_fs = (sd_root.resolve() / target_norm.lstrip("/")).resolve()
    root_resolved = sd_root.resolve()
    if root_resolved not in target_fs.parents:
        raise ValueError("Resolved path escaped SD root")
    target_fs.parent.mkdir(parents=True, exist_ok=True)
    target_fs.write_text(content, encoding="utf-8")
    return target_norm


INDEX_HTML = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<title>Deluge DDD Baseline — PC OLED & Pad Simulator</title>
<style>
  body { background:#111317; color:#e6edf3; font-family:system-ui,sans-serif; margin:20px; }
  .shell { max-width:980px; margin:auto; background:#1c2128; border-radius:12px; padding:18px; border:1px solid #30363d; }
  .top { display:flex; gap:18px; align-items:center; flex-wrap:wrap; margin-bottom:14px; }
  canvas#oled { background:#050b14; border:3px solid #444c56; image-rendering:pixelated; width:384px; height:144px; border-radius:6px; }
  .controls { display:flex; flex-direction:column; gap:8px; flex:1; min-width:260px; }
  .row { display:flex; gap:8px; align-items:center; flex-wrap:wrap; }
  button, select { background:#2d333b; color:#e6edf3; border:1px solid #444c56; border-radius:6px; padding:6px 10px; cursor:pointer; }
  button.active { background:#238636; border-color:#3fb950; }
  button.warn { background:#9e6a03; border-color:#d29922; }
  .grid { display:grid; grid-template-columns:repeat(16, 1fr); gap:5px; margin-top:12px; }
  .pad { aspect-ratio:1; border-radius:4px; background:#262c36; border:1px solid #373e47; cursor:pointer; }
  .pad.on { background:#38bdf8; box-shadow:0 0 8px #38bdf8; }
  .pad.head { outline:2px solid #f59e0b; }
  .badge { font-size:12px; color:#8b949e; }
  pre#log { background:#0d1117; padding:10px; border-radius:6px; max-height:160px; overflow:auto; font-size:12px; }
</style>
</head>
<body>
<div class="shell">
  <div class="top">
    <canvas id="oled" width="128" height="48"></canvas>
    <div class="controls">
      <div class="row">
        <select id="songSelect"></select>
        <button id="loadBtn">LOAD (Read-Only)</button>
        <button id="saveBtn" class="warn">SAVE (/DELUGE_DDD)</button>
      </div>
      <div class="row">
        <button id="playBtn">PLAY</button>
        <button id="stutterBtn">STUTTER</button>
        <button id="auditionBtn">RENDER C++ WAV</button>
      </div>
      <div class="badge" id="statusLine">SD Sandbox Active: /SONGS read-only, writes strictly inside /DELUGE_DDD/</div>
      <audio id="wavPlayer" controls style="width:100%; height:32px;"></audio>
    </div>
  </div>
  <div class="grid" id="padGrid"></div>
  <pre id="log"></pre>
</div>
<script>
const oled = document.getElementById('oled');
const ctx = oled.getContext('2d');
const padGrid = document.getElementById('padGrid');
const songSelect = document.getElementById('songSelect');
const logEl = document.getElementById('log');
let state = { path:'(none)', bpm:120, firmwareVersion:'4.1.4', playing:false, stutter:false, col:0, tracks:[], grid:Array.from({length:8},()=>Array(16).fill(0)) };
let timer = null;

function log(msg){ logEl.textContent = msg + "\\n" + logEl.textContent; }

function drawOled() {
  ctx.fillStyle = '#040914';
  ctx.fillRect(0, 0, 128, 48);
  ctx.fillStyle = '#7dd3fc';
  ctx.font = '8px monospace';
  const name = state.path.split('/').pop() || 'NEW SONG';
  ctx.fillText(name.slice(0, 18), 2, 9);
  ctx.fillRect(0, 12, 128, 1);
  ctx.fillText(`BPM:${state.bpm} ${state.playing ? 'PLAY' : 'STOP'}`, 2, 22);
  ctx.fillText(`TRK:${state.tracks.length} ${state.stutter ? 'STUT' : 'SAFE'}`, 2, 33);
  ctx.fillText('SD:/DELUGE_DDD', 2, 44);
}

function drawGrid() {
  padGrid.innerHTML = '';
  for (let r = 0; r < 8; r++) {
    for (let c = 0; c < 16; c++) {
      const div = document.createElement('div');
      div.className = 'pad' + (state.grid[r][c] ? ' on' : '') + (state.playing && state.col === c ? ' head' : '');
      div.onclick = () => { state.grid[r][c] ^= 1; drawGrid(); };
      padGrid.appendChild(div);
    }
  }
}

async function refreshSongs() {
  const res = await fetch('/api/songs');
  const data = await res.json();
  songSelect.innerHTML = '';
  for (const s of data.songs) {
    const opt = document.createElement('option');
    opt.value = s; opt.textContent = s;
    songSelect.appendChild(opt);
  }
  log(`Discovered ${data.songs.length} read-only songs under /SONGS`);
}

document.getElementById('loadBtn').onclick = async () => {
  if (!songSelect.value) return;
  const res = await fetch('/api/song?path=' + encodeURIComponent(songSelect.value));
  const data = await res.json();
  if (data.error) { log('LOAD ERROR: ' + data.error); return; }
  state = { ...state, ...data, col: 0 };
  drawOled(); drawGrid();
  log(`Loaded ${data.path} (fw=${data.firmwareVersion}, bpm=${data.bpm}, tracks=${data.tracks.length})`);
};

document.getElementById('saveBtn').onclick = async () => {
  if (!state.path || state.path === '(none)') return;
  const res = await fetch('/api/save?path=' + encodeURIComponent(state.path), { method: 'POST' });
  const data = await res.json();
  log(data.error ? 'SAVE ERROR: ' + data.error : 'SANDBOX SAVED -> ' + data.savedPath + ' (original untouched)');
};

document.getElementById('playBtn').onclick = () => {
  state.playing = !state.playing;
  document.getElementById('playBtn').classList.toggle('active', state.playing);
  if (timer) clearInterval(timer);
  if (state.playing) {
    const stepMs = Math.max(40, Math.round((60000 / state.bpm) / 4));
    timer = setInterval(() => { state.col = (state.col + 1) % 16; drawGrid(); }, stepMs);
  }
  drawOled(); drawGrid();
};

document.getElementById('stutterBtn').onclick = () => {
  state.stutter = !state.stutter;
  document.getElementById('stutterBtn').classList.toggle('active', state.stutter);
  drawOled();
};

document.getElementById('auditionBtn').onclick = async () => {
  if (!songSelect.value) return;
  log('Rendering C++ Layer 3 WAV for ' + songSelect.value + ' ...');
  const url = '/api/render?path=' + encodeURIComponent(songSelect.value);
  const res = await fetch(url);
  if (!res.ok) { log('Render unavailable: ' + await res.text()); return; }
  const blob = await res.blob();
  const player = document.getElementById('wavPlayer');
  player.src = URL.createObjectURL(blob);
  player.play();
  log('Playing exact C++ Layer 3 rendered WAV!');
};

drawOled(); drawGrid(); refreshSongs();
</script>
</body>
</html>
"""


def make_handler(sd_root: Path, audition_bin: Path | None):
    class Handler(BaseHTTPRequestHandler):
        def _send_json(self, payload: dict[str, Any], code: int = 200) -> None:
            raw = json.dumps(payload).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self) -> None:
            parsed = urllib.parse.urlparse(self.path)
            qs = urllib.parse.parse_qs(parsed.query)
            if parsed.path == "/":
                raw = INDEX_HTML.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            if parsed.path == "/api/songs":
                self._send_json({"songs": list_sd_songs(sd_root)})
                return
            if parsed.path == "/api/song":
                song_path = qs.get("path", [""])[0]
                try:
                    norm = safe_normalize_sd_path(song_path)
                    fs_path = resolve_icase(sd_root, norm)
                    if not fs_path:
                        self._send_json({"error": "Song not found"}, 404)
                        return
                    summary = summarize_song_xml(fs_path.read_text(encoding="utf-8", errors="replace"), norm)
                    self._send_json(summary)
                except Exception as exc:
                    self._send_json({"error": str(exc)}, 400)
                return
            if parsed.path == "/api/render":
                if not audition_bin or not audition_bin.exists():
                    self.send_response(501)
                    self.end_headers()
                    self.wfile.write(b"Pass --audition-bin <CoreSongAudition> to enable live C++ WAV rendering")
                    return
                song_path = qs.get("path", [""])[0]
                try:
                    norm = safe_normalize_sd_path(song_path)
                    with tempfile.TemporaryDirectory() as td:
                        out_wav = Path(td) / "preview.wav"
                        proc = subprocess.run(
                            [str(audition_bin), "--sd", str(sd_root), "--song", norm, "--out", str(out_wav), "--seconds", "8"],
                            capture_output=True, text=True, timeout=30
                        )
                        if proc.returncode != 0 or not out_wav.exists():
                            self.send_response(500)
                            self.end_headers()
                            self.wfile.write((proc.stderr or proc.stdout).encode("utf-8"))
                            return
                        wav_bytes = out_wav.read_bytes()
                    self.send_response(200)
                    self.send_header("Content-Type", "audio/wav")
                    self.send_header("Content-Length", str(len(wav_bytes)))
                    self.end_headers()
                    self.wfile.write(wav_bytes)
                except Exception as exc:
                    self.send_response(400)
                    self.end_headers()
                    self.wfile.write(str(exc).encode("utf-8"))
                return
            self.send_response(404)
            self.end_headers()

        def do_POST(self) -> None:
            parsed = urllib.parse.urlparse(self.path)
            qs = urllib.parse.parse_qs(parsed.query)
            if parsed.path == "/api/save":
                song_path = qs.get("path", [""])[0]
                try:
                    norm = safe_normalize_sd_path(song_path)
                    fs_path = resolve_icase(sd_root, norm)
                    if not fs_path:
                        self._send_json({"error": "Source song not found"}, 404)
                        return
                    saved = save_copy_on_write(sd_root, norm, fs_path.read_text(encoding="utf-8", errors="replace"))
                    self._send_json({"savedPath": saved})
                except Exception as exc:
                    self._send_json({"error": str(exc)}, 400)
                return
            self.send_response(404)
            self.end_headers()

    return Handler


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Interactive Deluge OLED + Pad PC Simulator (SD-sandboxed)")
    ap.add_argument("--sd", required=True, help="Path to local SD card backup folder (read-only /SONGS, writes to /DELUGE_DDD/)")
    ap.add_argument("--port", type=int, default=8765, help="Local HTTP port (default: 8765)")
    ap.add_argument("--audition-bin", help="Optional path to compiled CoreSongAudition binary for exact C++ WAV rendering")
    args = ap.parse_args(argv)

    sd_root = Path(args.sd).resolve()
    aud_bin = Path(args.audition_bin).resolve() if args.audition_bin else None
    server = HTTPServer(("127.0.0.1", args.port), make_handler(sd_root, aud_bin))
    print(f"Deluge DDD OLED Simulator listening at http://127.0.0.1:{args.port} (SD={sd_root})")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
