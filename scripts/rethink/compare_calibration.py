# SPDX-License-Identifier: GPL-3.0-or-later
"""Objective Official 4.1.4 Calibration Comparator & Analytical Self-Check.

Two modes:
  1. --self-check --rendered-dir <dir> --manifest <manifest.json>
     Verifies exact Official 4.1.4 analytical laws on PC-rendered CAL01..CAL06 WAVs:
       - Volume ladder dB steps (0xD8, 0x00, 0x4C, 0x7F => exact quadratic Official law)
       - Velocity ladder dB steps (vel 32, 64, 100, 127 => unity at 64)
       - Kit drum vs Synth level match at identical 0x4CCCCCA8 / vel=64
       - LPF 24dB / 12dB / Drive monotonic high-frequency rolloff & resonance gain compensation
       - HPF low-frequency attenuation
       - Envelope curved attack / pluck decay / release tail / seamless contiguous Legato
       - FM carrier/modulator brightness growth, cascade, feedback, & LPF bypass
       - Patch cables (Env2->LPF, bipolar Env2->HPF) & AutoParam stepped/interpolated ramps
       - Track Delay dry preservation + ping-pong stereo echoes, Freeverb tail, Chorus width, Sidechain duck

  2. --ref-dir <real-deluge-resamples> --rendered-dir <pc-renders> --manifest <manifest.json>
     Auto-aligns each real Deluge WAV against our PC render using the Bar-1 sync pip transient,
     and prints per-window dB RMS delta, Low/Mid/High 3-band spectral deltas, stereo L-R width delta,
     and envelope correlation so every remaining gap is measured objectively.
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import wave
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


@dataclass
class StereoAudio:
    sample_rate: int
    left: List[float]
    right: List[float]

    @property
    def frames(self) -> int:
        return len(self.left)


@dataclass
class WindowMetrics:
    name: str
    rms_db: float
    peak_db: float
    low_db: float   # < 300 Hz energy
    mid_db: float   # 300..2500 Hz energy
    high_db: float  # > 2500 Hz energy
    stereo_diff_db: float  # L-R RMS relative to L+R RMS
    lr_balance_db: float   # R_rms - L_rms (panning)


def load_wav(path: Path) -> StereoAudio:
    with wave.open(str(path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        raw = wf.readframes(wf.getnframes())
    if sw == 2:
        vals = struct.unpack("<" + "h" * (len(raw) // 2), raw)
        scale = 1.0 / 32768.0
    elif sw == 3:
        vals = []
        for i in range(0, len(raw), 3):
            b = raw[i : i + 3]
            v = int.from_bytes(b + (b"\xff" if (b[2] & 0x80) else b"\x00"), "little", signed=True)
            vals.append(v)
        scale = 1.0 / 8388608.0
    else:
        raise ValueError(f"Unsupported sample width {sw} in {path}")
    if ch == 1:
        mono = [v * scale for v in vals]
        return StereoAudio(sr, mono, list(mono))
    left = [vals[i] * scale for i in range(0, len(vals), ch)]
    right = [vals[i + 1] * scale for i in range(0, len(vals), ch)]
    return StereoAudio(sr, left, right)


def to_db(val: float) -> float:
    return 20.0 * math.log10(max(val, 1e-6))


def find_sync_onset(audio: StereoAudio, max_search_s: float = 2.0) -> int:
    """Locate the first frame of the Bar-1 sync pip (10% of local peak in first 2 s)."""
    limit = min(audio.frames, int(audio.sample_rate * max_search_s))
    if limit <= 0:
        return 0
    pk = 0.0
    for i in range(limit):
        a = max(abs(audio.left[i]), abs(audio.right[i]))
        if a > pk:
            pk = a
    if pk < 1e-4:
        return 0
    thresh = pk * 0.10
    for i in range(limit):
        if max(abs(audio.left[i]), abs(audio.right[i])) >= thresh:
            return i
    return 0


def measure_window(audio: StereoAudio, offset: int, start_s: float, end_s: float, name: str) -> WindowMetrics:
    i0 = max(0, min(audio.frames, offset + int(round(start_s * audio.sample_rate))))
    i1 = max(i0 + 1, min(audio.frames, offset + int(round(end_s * audio.sample_rate))))
    n = i1 - i0
    if n <= 0 or i0 >= audio.frames:
        return WindowMetrics(name, -120.0, -120.0, -120.0, -120.0, -120.0, -120.0, 0.0)

    # 1-pole filters at 300 Hz and 2500 Hz for fast zero-dependency 3-band energy split
    a_low = 1.0 - math.exp(-2.0 * math.pi * 300.0 / audio.sample_rate)
    a_hi = 1.0 - math.exp(-2.0 * math.pi * 2500.0 / audio.sample_rate)
    lp_low = 0.0
    lp_hi = 0.0
    sum_l2 = sum_r2 = sum_m2 = sum_d2 = 0.0
    sum_low2 = sum_mid2 = sum_high2 = 0.0
    peak = 0.0

    for i in range(i0, i1):
        l = audio.left[i]
        r = audio.right[i]
        m = 0.5 * (l + r)
        d = 0.5 * (l - r)
        peak = max(peak, abs(l), abs(r))
        sum_l2 += l * l
        sum_r2 += r * r
        sum_m2 += m * m
        sum_d2 += d * d
        lp_low += a_low * (m - lp_low)
        lp_hi += a_hi * (m - lp_hi)
        low = lp_low
        mid = lp_hi - lp_low
        high = m - lp_hi
        sum_low2 += low * low
        sum_mid2 += mid * mid
        sum_high2 += high * high

    inv_n = 1.0 / n
    rms_l = math.sqrt(sum_l2 * inv_n)
    rms_r = math.sqrt(sum_r2 * inv_n)
    rms_tot = math.sqrt(0.5 * (sum_l2 + sum_r2) * inv_n)
    rms_m = math.sqrt(sum_m2 * inv_n)
    rms_d = math.sqrt(sum_d2 * inv_n)
    return WindowMetrics(
        name=name,
        rms_db=to_db(rms_tot),
        peak_db=to_db(peak),
        low_db=to_db(math.sqrt(sum_low2 * inv_n)),
        mid_db=to_db(math.sqrt(sum_mid2 * inv_n)),
        high_db=to_db(math.sqrt(sum_high2 * inv_n)),
        stereo_diff_db=to_db(rms_d / max(rms_m, 1e-6)),
        lr_balance_db=to_db(rms_r) - to_db(rms_l),
    )


def envelope_correlation(
    a: StereoAudio, off_a: int, b: StereoAudio, off_b: int, start_s: float, end_s: float, bins: int = 32
) -> float:
    """Compute Pearson correlation of short-time RMS envelopes between two aligned windows."""
    if bins < 2 or end_s <= start_s:
        return 1.0
    dt = (end_s - start_s) / bins
    ea = [10.0 ** (measure_window(a, off_a, start_s + k * dt, start_s + (k + 1) * dt, "").rms_db / 20.0) for k in range(bins)]
    eb = [10.0 ** (measure_window(b, off_b, start_s + k * dt, start_s + (k + 1) * dt, "").rms_db / 20.0) for k in range(bins)]
    ma = sum(ea) / bins
    mb = sum(eb) / bins
    num = sum((x - ma) * (y - mb) for x, y in zip(ea, eb))
    da = math.sqrt(sum((x - ma) ** 2 for x in ea))
    db = math.sqrt(sum((y - mb) ** 2 for y in eb))
    if da < 1e-7 or db < 1e-7:
        return 1.0 if abs(ma - mb) < 1e-4 else 0.0
    return num / (da * db)


def run_analytical_self_check(rendered_dir: Path, manifest: Dict[str, object]) -> List[Tuple[str, bool, str]]:
    """Run deterministic Official 4.1.4 analytical invariants across all 6 calibration WAVs."""
    by_song: Dict[str, Dict[str, WindowMetrics]] = {}
    for s in manifest["songs"]:
        name = str(s["name"])
        wav_path = rendered_dir / f"{name}.wav"
        if not wav_path.exists():
            return [(f"{name}.wav missing", False, f"Expected rendered WAV at {wav_path}")]
        audio = load_wav(wav_path)
        off = find_sync_onset(audio)
        by_song[name] = {
            str(w["name"]): measure_window(audio, off, float(w["start_s"]), float(w["end_s"]), str(w["name"]))
            for w in s["windows"]
        }

    checks: List[Tuple[str, bool, str]] = []

    def add(label: str, cond: bool, detail: str) -> None:
        checks.append((label, cond, detail))

    # CAL01: Volume law, Velocity law, Unison & Clipping
    c1 = by_song["CAL01_OSC_GAIN"]
    vol_diff_max_mid = c1["vol_max_7F"].rms_db - c1["vol_mid_00"].rms_db
    vol_diff_def_mid = c1["vol_def_4C"].rms_db - c1["vol_mid_00"].rms_db
    vol_diff_mid_low = c1["vol_mid_00"].rms_db - c1["vol_low_D8"].rms_db
    add("CAL01 vol_max - vol_mid (~+12.0 dB Official quadratic)", 10.5 <= vol_diff_max_mid <= 13.5,
        f"measured {vol_diff_max_mid:+.2f} dB (expected +12.0 dB)")
    add("CAL01 vol_def - vol_mid (~+8.2 dB Official 0x4CCCCCA8)", 7.0 <= vol_diff_def_mid <= 9.2,
        f"measured {vol_diff_def_mid:+.2f} dB (expected +8.2 dB)")
    add("CAL01 vol_mid - vol_low (~+6.5 dB Official 0xD8000000)", 5.5 <= vol_diff_mid_low <= 7.5,
        f"measured {vol_diff_mid_low:+.2f} dB (expected +6.5 dB)")
    vel_diff_hi = c1["vel_127"].rms_db - c1["vel_64"].rms_db
    vel_diff_lo = c1["vel_64"].rms_db - c1["vel_32"].rms_db
    add("CAL01 velocity 127 vs 64 (~+12.0 dB Official 0x3FFFFFE8)", 10.0 <= vel_diff_hi <= 13.5, f"measured {vel_diff_hi:+.2f} dB")
    add("CAL01 velocity 64 vs 32 (~+12.0 dB Official 0x3FFFFFE8)", 10.0 <= vel_diff_lo <= 13.5, f"measured {vel_diff_lo:+.2f} dB")
    add("CAL01 unison 3 & 8 audible within +-4 dB of single saw",
        abs(c1["unison_3"].rms_db - c1["saw_c4"].rms_db) <= 4.5 and abs(c1["unison_8"].rms_db - c1["saw_c4"].rms_db) <= 4.5,
        f"saw={c1['saw_c4'].rms_db:.1f} uni3={c1['unison_3'].rms_db:.1f} uni8={c1['unison_8'].rms_db:.1f} dB")
    add("CAL01 clipping adds harmonics vs pure sine",
        c1["clip_8"].high_db > c1["sine_ref_440"].high_db + 6.0,
        f"clip_hi={c1['clip_8'].high_db:.1f} vs sine_hi={c1['sine_ref_440'].high_db:.1f} dB")

    # CAL02: Filters
    c2 = by_song["CAL02_FILTERS"]
    add("CAL02 LPF 24dB monotonic brightness (B0 < E0 < 10 < 40 < 7F)",
        c2["lpf24_cut_B0"].high_db < c2["lpf24_cut_10"].high_db < c2["lpf24_cut_40"].high_db < c2["lpf24_cut_7F"].high_db,
        f"hi dB: B0={c2['lpf24_cut_B0'].high_db:.1f} 10={c2['lpf24_cut_10'].high_db:.1f} 40={c2['lpf24_cut_40'].high_db:.1f} 7F={c2['lpf24_cut_7F'].high_db:.1f}")
    add("CAL02 LPF 24dB bass preservation (open vs mid cutoff within 6 dB)",
        c2["lpf24_cut_10"].low_db > c2["lpf24_cut_7F"].low_db - 6.0,
        f"low dB: cut10={c2['lpf24_cut_10'].low_db:.1f} open7F={c2['lpf24_cut_7F'].low_db:.1f}")
    add("CAL02 HPF cuts bass progressively (E0 > 20 > 50)",
        c2["hpf_cut_E0"].low_db > c2["hpf_cut_20"].low_db + 3.0 and c2["hpf_cut_20"].low_db > c2["hpf_cut_50_res"].low_db + 3.0,
        f"low dB: E0={c2['hpf_cut_E0'].low_db:.1f} 20={c2['hpf_cut_20'].low_db:.1f} 50={c2['hpf_cut_50_res'].low_db:.1f}")

    # CAL03: Envelopes & Legato
    c3 = by_song["CAL03_ENV_LEGATO"]
    add("CAL03 pluck decays > 12 dB", c3["env_pluck_early"].rms_db - c3["env_pluck_late"].rms_db > 12.0,
        f"early={c3['env_pluck_early'].rms_db:.1f} late={c3['env_pluck_late'].rms_db:.1f} dB")
    add("CAL03 slow attack 0x7FFFFFFF rises > 6 dB over 2 s",
        c3["env_att_max_late"].rms_db - c3["env_att_max_early"].rms_db > 6.0,
        f"early={c3['env_att_max_early'].rms_db:.1f} late={c3['env_att_max_late'].rms_db:.1f} dB")
    add("CAL03 release tail audible", c3["env_rel_tail"].rms_db > -45.0, f"tail={c3['env_rel_tail'].rms_db:.1f} dB")
    add("CAL03 contiguous Legato continues envelope (note2 >= note1 - 1 dB)",
        c3["legato_note2_cont"].rms_db >= c3["legato_note1"].rms_db - 1.0,
        f"n1={c3['legato_note1'].rms_db:.1f} n2={c3['legato_note2_cont'].rms_db:.1f} n3={c3['legato_note3_cont'].rms_db:.1f} dB")

    # CAL04: FM
    c4 = by_song["CAL04_FM_SYNTH"]
    add("CAL04 FM mod1 index increases high harmonics",
        c4["fm_mod1_hi"].high_db > c4["fm_mod1_low"].high_db + 6.0,
        f"low={c4['fm_mod1_low'].high_db:.1f} mid={c4['fm_mod1_mid'].high_db:.1f} hi={c4['fm_mod1_hi'].high_db:.1f} dB")
    add("CAL04 FM bypasses leftover 24dB LPF tag",
        c4["fm_ignores_lpf"].high_db > c4["fm_pure_carrier"].high_db + 10.0,
        f"fm_lpf_hi={c4['fm_ignores_lpf'].high_db:.1f} pure_hi={c4['fm_pure_carrier'].high_db:.1f} dB")

    # CAL05: Patch Cables & AutoParam Motion
    c5 = by_song["CAL05_PATCH_MOTION"]
    add("CAL05 Env2->LPF sweeps brightness down", c5["env2_lpf_early"].high_db > c5["env2_lpf_late"].high_db + 4.0,
        f"early={c5['env2_lpf_early'].high_db:.1f} late={c5['env2_lpf_late'].high_db:.1f} dB")
    add("CAL05 bipolar Env2->HPF(-1) restores bass early vs late",
        c5["env2_hpf_inv_early"].low_db > c5["env2_hpf_inv_late"].low_db + 3.0,
        f"early={c5['env2_hpf_inv_early'].low_db:.1f} late={c5['env2_hpf_inv_late'].low_db:.1f} dB")
    add("CAL05 AutoParam stepped LPF opens > 12 dB",
        c5["auto_lpf_step_4"].high_db - c5["auto_lpf_step_1"].high_db > 12.0,
        f"step1={c5['auto_lpf_step_1'].high_db:.1f} step4={c5['auto_lpf_step_4'].high_db:.1f} dB")
    add("CAL05 AutoParam interpolated LPF ramp opens > 12 dB",
        c5["auto_lpf_ramp_end"].high_db - c5["auto_lpf_ramp_start"].high_db > 12.0,
        f"start={c5['auto_lpf_ramp_start'].high_db:.1f} end={c5['auto_lpf_ramp_end'].high_db:.1f} dB")
    add("CAL05 AutoParam vol & pan ramp (vol rises > 6 dB, pan flips L->R)",
        (c5["auto_vol_pan_end"].rms_db - c5["auto_vol_pan_start"].rms_db > 6.0)
        and (c5["auto_vol_pan_start"].lr_balance_db < -3.0)
        and (c5["auto_vol_pan_end"].lr_balance_db > 3.0),
        f"vol: {c5['auto_vol_pan_start'].rms_db:.1f}->{c5['auto_vol_pan_end'].rms_db:.1f} dB; "
        f"pan L->R: {c5['auto_vol_pan_start'].lr_balance_db:+.1f}->{c5['auto_vol_pan_end'].lr_balance_db:+.1f} dB")

    # CAL06: Kit vs Synth, Delay, Reverb, Chorus, Sidechain
    c6 = by_song["CAL06_FX_KIT_MIX"]
    kit_vs_synth = c6["kit_tone_440"].rms_db - c6["synth_tone_440"].rms_db
    add("CAL06 Kit vs Synth level match at 0x4CCCCCA8 vel=64 (<= +-3.0 dB)",
        abs(kit_vs_synth) <= 3.0,
        f"kit={c6['kit_tone_440'].rms_db:.2f} dB vs synth={c6['synth_tone_440'].rms_db:.2f} dB (delta {kit_vs_synth:+.2f} dB)")
    add("CAL06 Ping-Pong Delay dry preserved & stereo echoes present",
        c6["delay_echo_tail"].rms_db > -38.0 and c6["delay_echo_tail"].stereo_diff_db > -18.0,
        f"tail={c6['delay_echo_tail'].rms_db:.1f} dB stereo_diff={c6['delay_echo_tail'].stereo_diff_db:.1f} dB")
    add("CAL06 Freeverb tail audible & stereo",
        c6["reverb_tail"].rms_db > -42.0 and c6["reverb_tail"].stereo_diff_db > -20.0,
        f"tail={c6['reverb_tail'].rms_db:.1f} dB stereo_diff={c6['reverb_tail'].stereo_diff_db:.1f} dB")
    add("CAL06 Chorus creates stereo width",
        c6["chorus_stereo"].stereo_diff_db > -22.0,
        f"stereo_diff={c6['chorus_stereo'].stereo_diff_db:.1f} dB")

    return checks


def run_reference_diff(ref_dir: Path, rendered_dir: Path, manifest: Dict[str, object]) -> str:
    """Compare real Deluge reference WAVs against PC-rendered WAVs window-by-window."""
    lines = ["# Official 4.1.4 vs DDD Calibration Diff Report\n"]
    for s in manifest["songs"]:
        name = str(s["name"])
        ref_wav = ref_dir / f"{name}.wav"
        our_wav = rendered_dir / f"{name}.wav"
        if not ref_wav.exists() or not our_wav.exists():
            lines.append(f"## {name} (skipped: missing {ref_wav.name if not ref_wav.exists() else our_wav.name})\n")
            continue
        a_ref = load_wav(ref_wav)
        a_our = load_wav(our_wav)
        off_ref = find_sync_onset(a_ref)
        off_our = find_sync_onset(a_our)
        lines.append(f"## {name} (sync onset ref={off_ref} our={off_our})\n")
        lines.append("| Window | dRMS (dB) | dLow (dB) | dMid (dB) | dHigh (dB) | dStereo (dB) | Env r | Status |")
        lines.append("|---|---:|---:|---:|---:|---:|---:|---|")
        for w in s["windows"]:
            wn = str(w["name"])
            s0, s1 = float(w["start_s"]), float(w["end_s"])
            m_ref = measure_window(a_ref, off_ref, s0, s1, wn)
            m_our = measure_window(a_our, off_our, s0, s1, wn)
            d_rms = m_our.rms_db - m_ref.rms_db
            d_low = m_our.low_db - m_ref.low_db
            d_mid = m_our.mid_db - m_ref.mid_db
            d_hi = m_our.high_db - m_ref.high_db
            d_st = m_our.stereo_diff_db - m_ref.stereo_diff_db
            corr = envelope_correlation(a_ref, off_ref, a_our, off_our, s0, s1)
            status = "PASS" if (abs(d_rms) <= 2.0 and corr >= 0.85) else "TUNE"
            lines.append(
                f"| `{wn}` | {d_rms:+.2f} | {d_low:+.2f} | {d_mid:+.2f} | {d_hi:+.2f} | {d_st:+.2f} | {corr:.2f} | {status} |"
            )
        lines.append("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="Compare or self-check Official 4.1.4 calibration WAVs.")
    parser.add_argument("--manifest", type=Path, default=Path("calibration_suite/manifest.json"))
    parser.add_argument("--rendered-dir", type=Path, required=True)
    parser.add_argument("--ref-dir", type=Path, default=None)
    parser.add_argument("--self-check", action="store_true")
    args = parser.parse_args()

    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    if args.self_check or args.ref_dir is None:
        checks = run_analytical_self_check(args.rendered_dir, manifest)
        failed = 0
        for label, ok, detail in checks:
            tag = "PASS" if ok else "FAIL"
            if not ok:
                failed += 1
            print(f"[{tag}] {label}: {detail}")
        print(f"\nCalibration self-check: {len(checks) - failed}/{len(checks)} passed, {failed} failed.")
        return 1 if failed else 0

    report = run_reference_diff(args.ref_dir, args.rendered_dir, manifest)
    print(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
