# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate the Official 4.1.4 Deluge Calibration Suite (6 deterministic songs + WAV fixtures).

Each song is 120 BPM (inputTickMagnitude=1 => 48 TPQN, timePerTimerTick=459), 8 bars (1536 ticks = 16.0 s):
  - Beat 0 (0.00s..0.50s): 1 kHz sync pip (6 ticks = 62.5 ms) for sample-accurate alignment.
  - Remaining 31 beats (0.50s..16.00s): isolated, non-overlapping feature calibration windows.

Songs are 100% pure Official 4.1.4 XML (zero community tags) so they load and resample identically
on both a physical Deluge (Official 4.1.4) and the host CoreSongAudition renderer.
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import wave
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

TPQN = 48
BAR_TICKS = TPQN * 4  # 192 ticks = 2.000 s at 120 BPM
SONG_BARS = 8
SONG_TICKS = BAR_TICKS * SONG_BARS  # 1536 ticks = 16.000 s
SAMPLE_RATE = 44100


def fmt_hex_i32(val: int) -> str:
    return f"0x{val & 0xFFFFFFFF:08X}"


def encode_autoparam(base: int, nodes: Sequence[Tuple[int, int, bool]]) -> str:
    """Encode Official 4.1.4 AutoParam hex string: 0x<8 base>[<8 val><8 pos|interp>]*."""
    parts = [f"0x{base & 0xFFFFFFFF:08X}"]
    for tick, val, interp in sorted(nodes, key=lambda n: n[0]):
        pos_u = (tick & 0x7FFFFFFF) | (0x80000000 if interp else 0)
        parts.append(f"{val & 0xFFFFFFFF:08X}{pos_u:08X}")
    return "".join(parts)


def encode_notes_hex(notes: Sequence[Tuple[int, int, int]]) -> str:
    """Encode Official 4.1.4 noteDataWithLift (22 hex chars/note: pos8, len8, vel2, lift2, prob2)."""
    if not notes:
        return ""
    parts = ["0x"]
    for pos, length, vel in sorted(notes, key=lambda n: n[0]):
        v = max(1, min(127, vel))
        parts.append(f"{pos:08X}{length:08X}{v:02X}4014")
    return "".join(parts)


@dataclass
class SynthTrackSpec:
    name: str
    notes: List[Tuple[int, int, int, int]]  # (pitch, pos_tick, len_tick, vel)
    mode: str = "subtractive"
    polyphonic: str = "poly"
    lpf_mode: str = "24dB"
    mod_fx_type: str = "none"
    osc1_type: str = "sine"
    osc2_type: str = "square"
    osc1_transpose: int = 0
    osc2_transpose: int = 0
    mod1_transpose: int = 0
    mod2_transpose: int = 0
    mod2_to_mod1: bool = False
    unison_num: int = 1
    unison_detune: int = 8
    clipping: int = 0
    lfo1_type: str = "sine"
    lfo1_sync: int = 0
    delay_ping_pong: bool = True
    delay_analog: bool = False
    delay_sync: int = 7
    params: Dict[str, str] = field(default_factory=dict)
    env1: Dict[str, str] = field(default_factory=dict)
    env2: Dict[str, str] = field(default_factory=dict)
    eq: Dict[str, str] = field(default_factory=dict)
    cables: List[Tuple[str, str, str]] = field(default_factory=list)


@dataclass
class DrumRowSpec:
    name: str
    sample_path: str
    sample_frames: int
    notes: List[Tuple[int, int, int]]  # (pos_tick, len_tick, vel)
    volume: str = "0x4CCCCCA8"
    pan: str = "0x00000000"
    lpf_freq: str = "0x7FFFFFFF"
    reverb: str = "0x80000000"
    polyphonic: str = "auto"
    sidechain_send: int = 0


def default_sound_params(overrides: Dict[str, str]) -> Dict[str, str]:
    base = {
        "oscAVolume": "0x7FFFFFFF",
        "oscBVolume": "0x80000000",
        "noiseVolume": "0x80000000",
        "volume": "0x4CCCCCA8",
        "pan": "0x00000000",
        "lpfFrequency": "0x7FFFFFFF",
        "lpfResonance": "0x80000000",
        "hpfFrequency": "0x80000000",
        "hpfResonance": "0x80000000",
        "lfo1Rate": "0x00000000",
        "lfo2Rate": "0x00000000",
        "modulator1Amount": "0x80000000",
        "modulator2Amount": "0x80000000",
        "modulator1Feedback": "0x80000000",
        "modulator2Feedback": "0x80000000",
        "carrier1Feedback": "0x80000000",
        "carrier2Feedback": "0x80000000",
        "oscAPulseWidth": "0x00000000",
        "oscBPulseWidth": "0x00000000",
        "portamento": "0x80000000",
        "delayFeedback": "0x80000000",
        "delayRate": "0x00000000",
        "reverbAmount": "0x80000000",
        "modFXDepth": "0x80000000",
        "modFXRate": "0x00000000",
        "modFXFeedback": "0x80000000",
        "modFXOffset": "0x00000000",
        "bitCrush": "0x80000000",
        "sampleRateReduction": "0x80000000",
        "compressorShape": "0xDC28F5B2",
    }
    base.update(overrides)
    return base


def sync_pip_track() -> SynthTrackSpec:
    """Bar 1 Beat 0 crisp 1 kHz-ish sync pip (B5=83, 987.77 Hz, 6 ticks = 62.5 ms)."""
    return SynthTrackSpec(
        name="SYNC",
        notes=[(83, 0, 6, 64)],
        osc1_type="sine",
        lpf_mode="off",
        params={"volume": "0x4CCCCCA8"},
        env1={"attack": "0x80000000", "decay": "0x80000000", "sustain": "0x7FFFFFFF", "release": "0x80000000"},
    )


def render_sound_instrument_xml(t: SynthTrackSpec) -> str:
    clip_attr = f'\n\t\t\tclippingAmount="{t.clipping}"' if t.clipping > 0 else ""
    osc_block = (
        f'\t\t\t<osc1 type="{t.osc1_type}" transpose="{t.osc1_transpose}" cents="0" retrigPhase="0" />\n'
        f'\t\t\t<osc2 type="{t.osc2_type}" transpose="{t.osc2_transpose}" cents="0" retrigPhase="0" />\n'
    )
    if t.mode == "fm":
        osc_block = (
            f'\t\t\t<osc1 transpose="{t.osc1_transpose}" cents="0" retrigPhase="0" />\n'
            f'\t\t\t<osc2 transpose="{t.osc2_transpose}" cents="0" retrigPhase="0" />\n'
            f'\t\t\t<modulator1 transpose="{t.mod1_transpose}" cents="0" retrigPhase="0" />\n'
            f'\t\t\t<modulator2 transpose="{t.mod2_transpose}" cents="0" retrigPhase="0" '
            f'toModulator1="{1 if t.mod2_to_mod1 else 0}" />\n'
        )
    return (
        f'\t\t<sound\n'
        f'\t\t\tpresetName="{t.name}"\n'
        f'\t\t\tpresetFolder="SYNTHS"\n'
        f'\t\t\tdefaultVelocity="64"\n'
        f'\t\t\tpolyphonic="{t.polyphonic}"\n'
        f'\t\t\tvoicePriority="1"\n'
        f'\t\t\tmode="{t.mode}"\n'
        f'\t\t\tlpfMode="{t.lpf_mode}"\n'
        f'\t\t\tmodFXType="{t.mod_fx_type}"{clip_attr}>\n'
        f'{osc_block}'
        f'\t\t\t<lfo1 type="{t.lfo1_type}" syncLevel="{t.lfo1_sync}" />\n'
        f'\t\t\t<lfo2 type="triangle" />\n'
        f'\t\t\t<unison num="{t.unison_num}" detune="{t.unison_detune}" />\n'
        f'\t\t\t<delay pingPong="{1 if t.delay_ping_pong else 0}" analog="{1 if t.delay_analog else 0}" '
        f'syncLevel="{t.delay_sync}" />\n'
        f'\t\t\t<compressor syncLevel="6" attack="327244" release="936" />\n'
        f'\t\t\t<arpeggiator mode="off" numOctaves="2" syncLevel="7" />\n'
        f'\t\t</sound>\n'
    )


def render_sound_clip_xml(t: SynthTrackSpec, loop_ticks: int) -> str:
    params = default_sound_params(t.params)
    env1 = {"attack": "0x80000000", "decay": "0xE6666654", "sustain": "0x7FFFFFFF", "release": "0x80000000"}
    env1.update(t.env1)
    env2 = {"attack": "0x80000000", "decay": "0xA0000000", "sustain": "0x80000000", "release": "0x80000000"}
    env2.update(t.env2)
    eq = {"bass": "0x00000000", "treble": "0x00000000", "bassFrequency": "0x00000000", "trebleFrequency": "0x00000000"}
    eq.update(t.eq)
    cables = [("velocity", "volume", "0x3FFFFFE8")] + list(t.cables)

    by_pitch: Dict[int, List[Tuple[int, int, int]]] = {}
    for pitch, pos, length, vel in t.notes:
        by_pitch.setdefault(pitch, []).append((pos, length, vel))

    sp_attrs = "\n".join(f'\t\t\t\t{k}="{v}"' for k, v in params.items())
    cable_lines = "".join(
        f'\t\t\t\t\t<patchCable source="{s}" destination="{d}" amount="{a}" />\n'
        for s, d, a in cables
    )
    row_lines = "".join(
        f'\t\t\t\t<noteRow y="{p}" muted="0" noteDataWithLift="{encode_notes_hex(ns)}" />\n'
        for p, ns in sorted(by_pitch.items())
    )
    return (
        f'\t\t<instrumentClip\n'
        f'\t\t\tinstrumentPresetName="{t.name}"\n'
        f'\t\t\tinstrumentPresetFolder="SYNTHS"\n'
        f'\t\t\tinKeyMode="1"\n'
        f'\t\t\tlength="{loop_ticks}"\n'
        f'\t\t\tsection="0"\n'
        f'\t\t\tisPlaying="1"\n'
        f'\t\t\tisSoloing="0">\n'
        f'\t\t\t<soundParams\n{sp_attrs}>\n'
        f'\t\t\t\t<envelope1 attack="{env1["attack"]}" decay="{env1["decay"]}" '
        f'sustain="{env1["sustain"]}" release="{env1["release"]}" />\n'
        f'\t\t\t\t<envelope2 attack="{env2["attack"]}" decay="{env2["decay"]}" '
        f'sustain="{env2["sustain"]}" release="{env2["release"]}" />\n'
        f'\t\t\t\t<patchCables>\n{cable_lines}\t\t\t\t</patchCables>\n'
        f'\t\t\t\t<equalizer bass="{eq["bass"]}" treble="{eq["treble"]}" '
        f'bassFrequency="{eq["bassFrequency"]}" trebleFrequency="{eq["trebleFrequency"]}" />\n'
        f'\t\t\t</soundParams>\n'
        f'\t\t\t<noteRows>\n{row_lines}\t\t\t</noteRows>\n'
        f'\t\t</instrumentClip>\n'
    )


def render_kit_xml(kit_name: str, rows: Sequence[DrumRowSpec], loop_ticks: int) -> Tuple[str, str]:
    sources_xml = []
    clip_rows_xml = []
    for idx, r in enumerate(rows):
        sc = f' sideChainSend="{r.sidechain_send}"' if r.sidechain_send else ""
        sources_xml.append(
            f'\t\t\t\t<sound name="{r.name}" polyphonic="{r.polyphonic}" voicePriority="1"{sc} '
            f'mode="subtractive" lpfMode="24dB" modFXType="none">\n'
            f'\t\t\t\t\t<osc1 type="sample" loopMode="1" reversed="0" timeStretchEnable="0" '
            f'fileName="{r.sample_path}"><zone startSamplePos="0" endSamplePos="{r.sample_frames}" /></osc1>\n'
            f'\t\t\t\t\t<lfo1 type="triangle" syncLevel="0" /><lfo2 type="triangle" />\n'
            f'\t\t\t\t\t<unison num="1" detune="8" />\n'
            f'\t\t\t\t</sound>\n'
        )
        clip_rows_xml.append(
            f'\t\t\t\t<noteRow drumIndex="{idx}" muted="0" noteDataWithLift="{encode_notes_hex(r.notes)}">\n'
            f'\t\t\t\t\t<soundParams volume="{r.volume}" pan="{r.pan}" lpfFrequency="{r.lpf_freq}" '
            f'reverbAmount="{r.reverb}" />\n'
            f'\t\t\t\t</noteRow>\n'
        )
    inst_xml = (
        f'\t\t<kit presetName="{kit_name}" presetFolder="KITS" defaultVelocity="64" '
        f'lpfMode="24dB" modFXType="none">\n'
        f'\t\t\t<delay pingPong="1" analog="0" syncLevel="7" />\n'
        f'\t\t\t<compressor syncLevel="6" attack="327244" release="936" />\n'
        f'\t\t\t<soundSources>\n{"".join(sources_xml)}\t\t\t</soundSources>\n'
        f'\t\t</kit>\n'
    )
    clip_xml = (
        f'\t\t<instrumentClip instrumentPresetName="{kit_name}" instrumentPresetFolder="KITS" '
        f'length="{loop_ticks}" section="0" isPlaying="1" isSoloing="0">\n'
        f'\t\t\t<kitParams reverbAmount="0x80000000" volume="0x3504F334" pan="0x00000000" '
        f'sidechainCompressorShape="0xDC28F5B2" modFXDepth="0x80000000" modFXRate="0xE0000000" '
        f'sampleRateReduction="0x80000000" bitCrush="0x80000000" />\n'
        f'\t\t\t<noteRows>\n{"".join(clip_rows_xml)}\t\t\t</noteRows>\n'
        f'\t\t</instrumentClip>\n'
    )
    return inst_xml, clip_xml


def build_song_xml(
    tracks: Sequence[SynthTrackSpec],
    kit: Optional[Tuple[str, Sequence[DrumRowSpec]]] = None,
    reverb_room: int = 1288490496,
    reverb_damp: int = 1546188288,
) -> str:
    inst_blocks = [render_sound_instrument_xml(t) for t in tracks]
    clip_blocks = [render_sound_clip_xml(t, SONG_TICKS) for t in tracks]
    if kit is not None:
        k_inst, k_clip = render_kit_xml(kit[0], kit[1], SONG_TICKS)
        inst_blocks.append(k_inst)
        clip_blocks.append(k_clip)

    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<song\n'
        '\tfirmwareVersion="4.1.4"\n'
        '\tearliestCompatibleFirmware="4.1.0-alpha"\n'
        '\ttimePerTimerTick="459"\n'
        '\ttimerTickFraction="0"\n'
        '\trootNote="0"\n'
        '\tinputTickMagnitude="1"\n'
        '\tswingAmount="0"\n'
        '\tswingInterval="7"\n'
        '\tlpfMode="24dB"\n'
        '\tmodFXType="none">\n'
        '\t<modeNotes><modeNote>0</modeNote><modeNote>2</modeNote><modeNote>4</modeNote>'
        '<modeNote>5</modeNote><modeNote>7</modeNote><modeNote>9</modeNote><modeNote>11</modeNote></modeNotes>\n'
        f'\t<reverb roomSize="{reverb_room}" dampening="{reverb_damp}" width="2147483647" pan="0" />\n'
        '\t<delay pingPong="1" analog="0" syncLevel="7" />\n'
        '\t<compressor syncLevel="6" attack="327244" release="936" />\n'
        '\t<songParams reverbAmount="0x80000000" volume="0x3504F334" pan="0x00000000" '
        'sidechainCompressorShape="0xDC28F5B2" modFXDepth="0x80000000" modFXRate="0xE0000000" '
        'sampleRateReduction="0x80000000" bitCrush="0x80000000" />\n'
        '\t<instruments>\n'
        f'{"".join(inst_blocks)}'
        '\t</instruments>\n'
        '\t<sections><section id="0" numRepeats="-1" /></sections>\n'
        '\t<sessionClips>\n'
        f'{"".join(clip_blocks)}'
        '\t</sessionClips>\n'
        '</song>\n'
    )


def write_wav_mono16(path: Path, samples: Sequence[float]) -> int:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SAMPLE_RATE)
        packed = struct.pack(
            "<" + "h" * len(samples),
            *(max(-32767, min(32767, int(round(s * 32767.0)))) for s in samples),
        )
        wf.writeframes(packed)
    return len(samples)


def generate_reference_samples(samples_dir: Path) -> Dict[str, int]:
    """Generate deterministic calibration WAV samples (pure 440 Hz tone, kick, hi-hat)."""
    n_tone = SAMPLE_RATE // 2  # 0.50 s pure 440 Hz sine @ 0.80 peak
    tone = [0.80 * math.sin(2.0 * math.pi * 440.0 * i / SAMPLE_RATE) for i in range(n_tone)]
    n_kick = SAMPLE_RATE // 3  # 0.33 s synthetic kick
    kick = []
    ph = 0.0
    for i in range(n_kick):
        t = i / SAMPLE_RATE
        freq = 50.0 + 110.0 * math.exp(-t * 30.0)
        ph += 2.0 * math.pi * freq / SAMPLE_RATE
        kick.append(0.85 * math.sin(ph) * math.exp(-t * 11.0))
    n_hat = SAMPLE_RATE // 2  # 0.50 s metallic hat (for choke test)
    hat = []
    rng = 0x12345678
    for i in range(n_hat):
        rng ^= (rng << 13) & 0xFFFFFFFF
        rng ^= (rng >> 17) & 0xFFFFFFFF
        rng ^= (rng << 5) & 0xFFFFFFFF
        white = ((rng & 0xFFFF) / 32768.0) - 1.0
        hat.append(0.70 * white * math.exp(-(i / SAMPLE_RATE) * 4.5))
    return {
        "CAL_TONE.WAV": write_wav_mono16(samples_dir / "CAL_TONE.WAV", tone),
        "CAL_KICK.WAV": write_wav_mono16(samples_dir / "CAL_KICK.WAV", kick),
        "CAL_HAT.WAV": write_wav_mono16(samples_dir / "CAL_HAT.WAV", hat),
    }


def make_cal01() -> Tuple[str, List[Dict[str, object]]]:
    """CAL01: Oscillators, Volume Ladder, Velocity Ladder, Unison & Clipping."""
    tracks = [
        sync_pip_track(),
        SynthTrackSpec("SINE_REF", [(69, 48, 42, 64)], osc1_type="sine", lpf_mode="off"),
        SynthTrackSpec("SAW", [(60, 96, 42, 64)], osc1_type="saw", lpf_mode="off"),
        SynthTrackSpec("ANALOG_SAW", [(60, 144, 42, 64)], osc1_type="analogSaw", lpf_mode="off"),
        SynthTrackSpec("SQUARE_50", [(60, 192, 42, 64)], osc1_type="square", lpf_mode="off"),
        SynthTrackSpec("SQUARE_PW", [(60, 240, 42, 64)], osc1_type="square", lpf_mode="off",
                       params={"oscAPulseWidth": "0x58000000"}),
        SynthTrackSpec("TRIANGLE", [(60, 288, 42, 64)], osc1_type="triangle", lpf_mode="off"),
        SynthTrackSpec("RINGMOD", [(60, 336, 42, 64)], mode="ringmod", osc1_type="sine", osc2_type="sine",
                       osc2_transpose=7, lpf_mode="off", params={"oscBVolume": "0x7FFFFFFF"}),
        # Volume ladder (vel=64): 0xD8000000, 0x00000000, 0x4CCCCCA8, 0x7FFFFFFF
        SynthTrackSpec("VOL_LOW", [(69, 384, 42, 64)], osc1_type="sine", lpf_mode="off", params={"volume": "0xD8000000"}),
        SynthTrackSpec("VOL_MID", [(69, 432, 42, 64)], osc1_type="sine", lpf_mode="off", params={"volume": "0x00000000"}),
        SynthTrackSpec("VOL_DEF", [(69, 480, 42, 64)], osc1_type="sine", lpf_mode="off", params={"volume": "0x4CCCCCA8"}),
        SynthTrackSpec("VOL_MAX", [(69, 528, 42, 64)], osc1_type="sine", lpf_mode="off", params={"volume": "0x7FFFFFFF"}),
        # Velocity ladder (vol=0x00000000): vel 32, 64, 100, 127
        SynthTrackSpec("VEL_LADDER", [(69, 576, 42, 32), (69, 624, 42, 64), (69, 672, 42, 100), (69, 720, 42, 127)],
                       osc1_type="sine", lpf_mode="off", params={"volume": "0x00000000"}),
        # Unison 1 vs 3 vs 8 + Clipping 0 vs 8
        SynthTrackSpec("UNI_3", [(48, 768, 84, 64)], osc1_type="saw", lpf_mode="off", unison_num=3, unison_detune=20),
        SynthTrackSpec("UNI_8", [(48, 864, 84, 64)], osc1_type="saw", lpf_mode="off", unison_num=8, unison_detune=20),
        SynthTrackSpec("CLIP_8", [(69, 960, 84, 64)], osc1_type="sine", lpf_mode="off", clipping=8),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "sine_ref_440", "start_s": 0.55, "end_s": 0.90},
        {"name": "saw_c4", "start_s": 1.05, "end_s": 1.40},
        {"name": "analog_saw_c4", "start_s": 1.55, "end_s": 1.90},
        {"name": "square_50", "start_s": 2.05, "end_s": 2.40},
        {"name": "square_pw", "start_s": 2.55, "end_s": 2.90},
        {"name": "triangle", "start_s": 3.05, "end_s": 3.40},
        {"name": "ringmod", "start_s": 3.55, "end_s": 3.90},
        {"name": "vol_low_D8", "start_s": 4.05, "end_s": 4.40},
        {"name": "vol_mid_00", "start_s": 4.55, "end_s": 4.90},
        {"name": "vol_def_4C", "start_s": 5.05, "end_s": 5.40},
        {"name": "vol_max_7F", "start_s": 5.55, "end_s": 5.90},
        {"name": "vel_32", "start_s": 6.05, "end_s": 6.40},
        {"name": "vel_64", "start_s": 6.55, "end_s": 6.90},
        {"name": "vel_100", "start_s": 7.05, "end_s": 7.40},
        {"name": "vel_127", "start_s": 7.55, "end_s": 7.90},
        {"name": "unison_3", "start_s": 8.05, "end_s": 8.85},
        {"name": "unison_8", "start_s": 9.05, "end_s": 9.85},
        {"name": "clip_8", "start_s": 10.05, "end_s": 10.85},
    ]
    return build_song_xml(tracks), windows


def make_cal02() -> Tuple[str, List[Dict[str, object]]]:
    """CAL02: LPF 24dB / 12dB / 24dB Drive cutoff & resonance + HPF ladder."""
    tracks = [
        sync_pip_track(),
        SynthTrackSpec("LPF24_B0", [(36, 48, 42, 64)], osc1_type="saw", lpf_mode="24dB", params={"lpfFrequency": "0xB0000000"}),
        SynthTrackSpec("LPF24_E0", [(36, 96, 42, 64)], osc1_type="saw", lpf_mode="24dB", params={"lpfFrequency": "0xE0000000"}),
        SynthTrackSpec("LPF24_10", [(36, 144, 42, 64)], osc1_type="saw", lpf_mode="24dB", params={"lpfFrequency": "0x10000000"}),
        SynthTrackSpec("LPF24_40", [(36, 192, 42, 64)], osc1_type="saw", lpf_mode="24dB", params={"lpfFrequency": "0x40000000"}),
        SynthTrackSpec("LPF24_7F", [(36, 240, 42, 64)], osc1_type="saw", lpf_mode="24dB", params={"lpfFrequency": "0x7FFFFFFF"}),
        SynthTrackSpec("LPF24_RES_MID", [(36, 288, 84, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": "0x10000000", "lpfResonance": "0x10000000"}),
        SynthTrackSpec("LPF24_RES_HI", [(36, 384, 84, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": "0x10000000", "lpfResonance": "0x50000000"}),
        SynthTrackSpec("LPF12_RES", [(36, 480, 84, 64)], osc1_type="saw", lpf_mode="12dB",
                       params={"lpfFrequency": "0x10000000", "lpfResonance": "0x30000000"}),
        SynthTrackSpec("LPF24_DRIVE", [(36, 576, 84, 64)], osc1_type="saw", lpf_mode="24dBDrive",
                       params={"lpfFrequency": "0x10000000", "lpfResonance": "0x30000000"}),
        SynthTrackSpec("HPF_E0", [(36, 672, 42, 64)], osc1_type="saw", lpf_mode="off", params={"hpfFrequency": "0xE0000000"}),
        SynthTrackSpec("HPF_20", [(36, 720, 42, 64)], osc1_type="saw", lpf_mode="off", params={"hpfFrequency": "0x20000000"}),
        SynthTrackSpec("HPF_60_RES", [(36, 768, 84, 64)], osc1_type="saw", lpf_mode="off",
                       params={"hpfFrequency": "0x50000000", "hpfResonance": "0x20000000"}),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "lpf24_cut_B0", "start_s": 0.55, "end_s": 0.90},
        {"name": "lpf24_cut_E0", "start_s": 1.05, "end_s": 1.40},
        {"name": "lpf24_cut_10", "start_s": 1.55, "end_s": 1.90},
        {"name": "lpf24_cut_40", "start_s": 2.05, "end_s": 2.40},
        {"name": "lpf24_cut_7F", "start_s": 2.55, "end_s": 2.90},
        {"name": "lpf24_res_mid", "start_s": 3.05, "end_s": 3.85},
        {"name": "lpf24_res_hi", "start_s": 4.05, "end_s": 4.85},
        {"name": "lpf12_res", "start_s": 5.05, "end_s": 5.85},
        {"name": "lpf24_drive", "start_s": 6.05, "end_s": 6.85},
        {"name": "hpf_cut_E0", "start_s": 7.05, "end_s": 7.40},
        {"name": "hpf_cut_20", "start_s": 7.55, "end_s": 7.90},
        {"name": "hpf_cut_50_res", "start_s": 8.05, "end_s": 8.85},
    ]
    return build_song_xml(tracks), windows


def make_cal03() -> Tuple[str, List[Dict[str, object]]]:
    """CAL03: Envelopes (Curved Attack, Decay, Sustain, Release), Legato & Portamento."""
    tracks = [
        sync_pip_track(),
        SynthTrackSpec("ENV_PLUCK", [(60, 48, 90, 64)], osc1_type="saw", lpf_mode="off",
                       env1={"attack": "0x80000000", "decay": "0xB0000000", "sustain": "0x80000000", "release": "0x80000000"}),
        SynthTrackSpec("ENV_ATT_MED", [(60, 144, 140, 64)], osc1_type="sine", lpf_mode="off",
                       env1={"attack": "0x20000000", "decay": "0x7FFFFFFF", "sustain": "0x7FFFFFFF", "release": "0x80000000"}),
        SynthTrackSpec("ENV_ATT_MAX", [(60, 288, 280, 64)], osc1_type="sine", lpf_mode="off",
                       env1={"attack": "0x7FFFFFFF", "decay": "0x7FFFFFFF", "sustain": "0x7FFFFFFF", "release": "0x80000000"}),
        SynthTrackSpec("ENV_REL_LONG", [(60, 576, 48, 64)], osc1_type="sine", lpf_mode="off",
                       env1={"attack": "0x80000000", "decay": "0x7FFFFFFF", "sustain": "0x7FFFFFFF", "release": "0x20000000"}),
        # Contiguous Legato + Slow Attack + Portamento
        SynthTrackSpec("LEGATO_GLIDE", [(48, 768, 96, 64), (60, 864, 96, 64), (55, 960, 96, 64)],
                       osc1_type="saw", polyphonic="legato", lpf_mode="24dB",
                       params={"lpfFrequency": "0x20000000", "portamento": "0x20000000"},
                       env1={"attack": "0x50000000", "decay": "0x7FFFFFFF", "sustain": "0x7FFFFFFF", "release": "0xA0000000"}),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "env_pluck_early", "start_s": 0.50, "end_s": 0.70},
        {"name": "env_pluck_late", "start_s": 0.90, "end_s": 1.30},
        {"name": "env_att_med_rise", "start_s": 1.50, "end_s": 2.90},
        {"name": "env_att_max_early", "start_s": 3.05, "end_s": 3.55},
        {"name": "env_att_max_late", "start_s": 5.00, "end_s": 5.80},
        {"name": "env_rel_tail", "start_s": 6.55, "end_s": 7.60},
        {"name": "legato_note1", "start_s": 8.05, "end_s": 8.95},
        {"name": "legato_note2_cont", "start_s": 9.05, "end_s": 9.95},
        {"name": "legato_note3_cont", "start_s": 10.05, "end_s": 10.95},
    ]
    return build_song_xml(tracks), windows


def make_cal04() -> Tuple[str, List[Dict[str, object]]]:
    """CAL04: FM Carriers, Mod1/Mod2 Index, mod2ToMod1 Cascade & Carrier/Mod Feedback."""
    tracks = [
        sync_pip_track(),
        SynthTrackSpec("FM_PURE", [(60, 48, 84, 64)], mode="fm"),
        SynthTrackSpec("FM_DUAL_CAR", [(60, 144, 84, 64)], mode="fm", osc2_transpose=12,
                       params={"oscBVolume": "0x4CCCCCA8"}),
        SynthTrackSpec("FM_MOD1_LOW", [(60, 240, 84, 64)], mode="fm", params={"modulator1Amount": "0xC0000000"}),
        SynthTrackSpec("FM_MOD1_MID", [(60, 336, 84, 64)], mode="fm", params={"modulator1Amount": "0x00000000"}),
        SynthTrackSpec("FM_MOD1_HI", [(60, 432, 84, 64)], mode="fm", params={"modulator1Amount": "0x40000000"}),
        SynthTrackSpec("FM_CASCADE", [(60, 528, 84, 64)], mode="fm", mod1_transpose=0, mod2_transpose=19,
                       mod2_to_mod1=True,
                       params={"modulator1Amount": "0x00000000", "modulator2Amount": "0x00000000"}),
        SynthTrackSpec("FM_CAR_FB", [(60, 624, 84, 64)], mode="fm", params={"carrier1Feedback": "0x40000000"}),
        SynthTrackSpec("FM_MOD_FB", [(60, 720, 84, 64)], mode="fm",
                       params={"modulator1Amount": "0x00000000", "modulator1Feedback": "0x40000000"}),
        # Leftover LPF tag on FM patch MUST be bypassed per Official 4.1.4 sound.cpp:3261!
        SynthTrackSpec("FM_BYPASS_LPF", [(60, 816, 84, 64)], mode="fm", lpf_mode="24dB",
                       params={"lpfFrequency": "0x10000000", "modulator1Amount": "0x20000000"}),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "fm_pure_carrier", "start_s": 0.55, "end_s": 1.35},
        {"name": "fm_dual_carrier", "start_s": 1.55, "end_s": 2.35},
        {"name": "fm_mod1_low", "start_s": 2.55, "end_s": 3.35},
        {"name": "fm_mod1_mid", "start_s": 3.55, "end_s": 4.35},
        {"name": "fm_mod1_hi", "start_s": 4.55, "end_s": 5.35},
        {"name": "fm_mod2_to_mod1", "start_s": 5.55, "end_s": 6.35},
        {"name": "fm_carrier1_fb", "start_s": 6.55, "end_s": 7.35},
        {"name": "fm_mod1_fb", "start_s": 7.55, "end_s": 8.35},
        {"name": "fm_ignores_lpf", "start_s": 8.55, "end_s": 9.35},
    ]
    return build_song_xml(tracks), windows


def make_cal05() -> Tuple[str, List[Dict[str, object]]]:
    """CAL05: Patch Cables (Env2->LPF/HPF, LFO1 Sync->Res, LFO1->Pitch) & AutoParam Motion."""
    lpf_step_auto = encode_autoparam(
        -1073741824,
        [(480, -1073741824, False), (528, 0, False), (576, 1073741824, False), (624, 2147483647, False)],
    )
    lpf_ramp_auto = encode_autoparam(
        -1342177280,
        [(672, -1342177280, False), (864, 2147483647, True)],
    )
    vol_pan_vol = encode_autoparam(
        -1073741824,
        [(864, -1073741824, False), (1056, 2147483647, True)],
    )
    vol_pan_pan = encode_autoparam(
        -1610612736,
        [(864, -1610612736, False), (1056, 1610612736, True)],
    )
    tracks = [
        sync_pip_track(),
        SynthTrackSpec("ENV2_LPF", [(48, 48, 90, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": "0xE0000000"},
                       env2={"attack": "0x80000000", "decay": "0xC0000000", "sustain": "0x80000000", "release": "0x80000000"},
                       cables=[("envelope2", "lpfFrequency", "0x30000000")]),
        SynthTrackSpec("ENV2_HPF_INV", [(48, 144, 90, 64)], osc1_type="saw", lpf_mode="off",
                       params={"hpfFrequency": "0x50000000"},
                       env2={"attack": "0x80000000", "decay": "0xC0000000", "sustain": "0x80000000", "release": "0x80000000"},
                       cables=[("envelope2", "hpfFrequency", "0xC0000018")]),
        SynthTrackSpec("LFO1_SYNC_RES", [(48, 240, 180, 64)], osc1_type="saw", lpf_mode="24dB",
                       lfo1_type="square", lfo1_sync=6,
                       params={"lpfFrequency": "0x10000000", "lpfResonance": "0xC0000000"},
                       cables=[("lfo1", "lpfResonance", "0x3FFFFFE8")]),
        SynthTrackSpec("AUTO_STEP", [(48, 480, 186, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": lpf_step_auto}),
        SynthTrackSpec("AUTO_RAMP", [(48, 672, 186, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": lpf_ramp_auto}),
        SynthTrackSpec("AUTO_VOL_PAN", [(60, 864, 186, 64)], osc1_type="sine", lpf_mode="off",
                       params={"volume": vol_pan_vol, "pan": vol_pan_pan}),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "env2_lpf_early", "start_s": 0.50, "end_s": 0.70},
        {"name": "env2_lpf_late", "start_s": 1.00, "end_s": 1.35},
        {"name": "env2_hpf_inv_early", "start_s": 1.50, "end_s": 1.70},
        {"name": "env2_hpf_inv_late", "start_s": 2.00, "end_s": 2.35},
        {"name": "lfo1_sync_res", "start_s": 2.55, "end_s": 4.35},
        {"name": "auto_lpf_step_1", "start_s": 5.05, "end_s": 5.45},
        {"name": "auto_lpf_step_4", "start_s": 6.55, "end_s": 6.95},
        {"name": "auto_lpf_ramp_start", "start_s": 7.05, "end_s": 7.45},
        {"name": "auto_lpf_ramp_end", "start_s": 8.55, "end_s": 8.95},
        {"name": "auto_vol_pan_start", "start_s": 9.05, "end_s": 9.45},
        {"name": "auto_vol_pan_end", "start_s": 10.55, "end_s": 10.95},
    ]
    return build_song_xml(tracks), windows


def make_cal06(sample_lengths: Dict[str, int]) -> Tuple[str, List[Dict[str, object]]]:
    """CAL06: Kit vs Synth Level Match, Choke Group, Delay, Reverb, Chorus, EQ/SRR & Sidechain."""
    kit_rows = [
        DrumRowSpec("TONE_KIT", "SAMPLES/CALIB/CAL_TONE.WAV", sample_lengths["CAL_TONE.WAV"],
                    [(48, 42, 64)], volume="0x4CCCCCA8"),
        DrumRowSpec("HAT_OPEN", "SAMPLES/CALIB/CAL_HAT.WAV", sample_lengths["CAL_HAT.WAV"],
                    [(144, 48, 64)], volume="0x4CCCCCA8", polyphonic="choke"),
        DrumRowSpec("KICK_CHK", "SAMPLES/CALIB/CAL_KICK.WAV", sample_lengths["CAL_KICK.WAV"],
                    [(156, 12, 64), (768, 12, 64), (816, 12, 64), (864, 12, 64), (912, 12, 64)],
                    volume="0x4CCCCCA8", polyphonic="choke", sidechain_send=2147483647),
    ]
    tracks = [
        sync_pip_track(),
        # Synth sine 440 Hz @ 0x4CCCCCA8 vel=64 right next to Kit 440 Hz WAV @ 0x4CCCCCA8 vel=64
        SynthTrackSpec("TONE_SYNTH", [(69, 96, 42, 64)], osc1_type="sine", lpf_mode="off",
                       params={"volume": "0x4CCCCCA8"}),
        # Track Delay Ping-Pong Analog (16th note, 50% feedback)
        SynthTrackSpec("DELAY_PP", [(69, 240, 12, 64)], osc1_type="sine", lpf_mode="off",
                       delay_ping_pong=True, delay_analog=True, delay_sync=7,
                       params={"delayFeedback": "0x00000000"}),
        # Shared Freeverb send
        SynthTrackSpec("REVERB_SEND", [(69, 384, 18, 64)], osc1_type="sine", lpf_mode="off",
                       params={"reverbAmount": "0x40000000"}),
        # Track Chorus
        SynthTrackSpec("CHORUS_FX", [(60, 528, 90, 64)], osc1_type="saw", lpf_mode="24dB",
                       mod_fx_type="chorus",
                       params={"lpfFrequency": "0x30000000", "modFXDepth": "0x20000000", "modFXRate": "0x00000000"}),
        # Track SRR + EQ Bass boost
        SynthTrackSpec("SRR_EQ", [(48, 624, 90, 64)], osc1_type="saw", lpf_mode="off",
                       params={"sampleRateReduction": "0x00000000"},
                       eq={"bass": "0x40000000", "treble": "0xC0000000"}),
        # Sidechain ducking + pre-sidechain reverb tail
        SynthTrackSpec("SIDECHAIN_PAD", [(48, 768, 192, 64)], osc1_type="saw", lpf_mode="24dB",
                       params={"lpfFrequency": "0x20000000", "reverbAmount": "0x20000000"},
                       cables=[("compressor", "volumePostReverbSend", "0x38000000")]),
    ]
    windows = [
        {"name": "sync_pip", "start_s": 0.0, "end_s": 0.25},
        {"name": "kit_tone_440", "start_s": 0.55, "end_s": 0.90},
        {"name": "synth_tone_440", "start_s": 1.05, "end_s": 1.40},
        {"name": "choke_group_cut", "start_s": 1.65, "end_s": 2.00},
        {"name": "delay_dry_hit", "start_s": 2.50, "end_s": 2.62},
        {"name": "delay_echo_tail", "start_s": 2.65, "end_s": 3.40},
        {"name": "reverb_tail", "start_s": 4.25, "end_s": 5.20},
        {"name": "chorus_stereo", "start_s": 5.55, "end_s": 6.35},
        {"name": "srr_eq_grit", "start_s": 6.55, "end_s": 7.35},
        {"name": "sidechain_duck", "start_s": 8.00, "end_s": 9.95},
    ]
    return build_song_xml(tracks, kit=("CALKIT", kit_rows)), windows


def generate_suite(output_root: Path) -> Dict[str, object]:
    songs_dir = output_root / "SONGS" / "CALIB"
    samples_dir = output_root / "SAMPLES" / "CALIB"
    songs_dir.mkdir(parents=True, exist_ok=True)
    sample_lengths = generate_reference_samples(samples_dir)

    builders = [
        ("CAL01_OSC_GAIN.XML", lambda: make_cal01()),
        ("CAL02_FILTERS.XML", lambda: make_cal02()),
        ("CAL03_ENV_LEGATO.XML", lambda: make_cal03()),
        ("CAL04_FM_SYNTH.XML", lambda: make_cal04()),
        ("CAL05_PATCH_MOTION.XML", lambda: make_cal05()),
        ("CAL06_FX_KIT_MIX.XML", lambda: make_cal06(sample_lengths)),
    ]
    manifest: Dict[str, object] = {
        "firmwareVersion": "4.1.4",
        "bpm": 120,
        "tpqn": TPQN,
        "duration_s": 16.0,
        "songs": [],
    }
    for filename, fn in builders:
        xml_text, windows = fn()
        (songs_dir / filename).write_text(xml_text, encoding="utf-8", newline="\n")
        manifest["songs"].append({
            "file": f"/SONGS/CALIB/{filename}",
            "name": filename[:-4],
            "windows": windows,
        })
    (output_root / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate Official 4.1.4 Deluge Calibration Suite.")
    parser.add_argument("--out", type=Path, default=Path("calibration_suite"), help="Output root directory")
    args = parser.parse_args()
    manifest = generate_suite(args.out)
    print(f"Generated {len(manifest['songs'])} Official 4.1.4 calibration songs under {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
