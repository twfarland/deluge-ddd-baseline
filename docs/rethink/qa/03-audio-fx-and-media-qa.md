# Manual QA 03 — Audio Synthesis, Stereo FX, Multisamples, Looper, and 30-Minute Soak

> **Target layer:** Layer 5 (`T049`).
> **Behavioral references:** `CORE-031`..`CORE-042`, `CORE-045`, `CORE-046`.
> **Reminder:** Host/QEMU timing does NOT prove RZ/A1L hardware timing. This script is the real-time hardware sign-off gate.

## 1. Objectives
1. Verify clean 44.1 kHz / 24-bit codec I2S DMA streaming with zero pops, clicks, DC offset, or buffer underruns under polyphonic load.
2. Validate Subtractive (ModMatrix + MPE/Aftertouch), 2-operator FM, Wavetable, Multisample/Kit (`Cut`/`Once`/`Loop`/`Stretch`), and Audio Clip Looper + Resampling.
3. Validate Stereo Master Mixer (Delay, Reverb, Chorus/Flanger/Phaser, 2-band EQ, Sidechain/Compressor, Stutter).
4. Pass a **30-minute continuous polyphonic hardware soak** with live interaction and zero xruns/hangs.

## 2. Test Checklist

| ID | Engine / FX / Scenario | Pass Criteria | Result |
| --- | --- | --- | --- |
| **AUD-01** | **Subtractive + ModMatrix:** Play 6-voice chord; sweep LPF cutoff & resonance; modulate cutoff from Env2 and pan from LFO1 | Smooth zipper-free sweep; stereo image moves cleanly; self-oscillation stays bounded (no NaN/rail lock) | `NOT-RUN` |
| **AUD-02** | **2-op FM Synth:** Play 4-voice FM patch; sweep modulator feedback & index | Clean classic FM bell/bass timbre; zero aliasing explosion or runaway feedback | `NOT-RUN` |
| **AUD-03** | **Wavetable Synth:** Load wavetable; morph wave position from 0% to 100% via gold encoder & LFO | Smooth interpolation across cycles; zero step clicks | `NOT-RUN` |
| **AUD-04** | **Multisample & Kit Modes:** Trigger samples in `CUT`, `ONCE`, `LOOP`, and `STRETCH` modes from `/SAMPLES` | `CUT` stops on gate-off; `ONCE` plays full one-shot; `LOOP` sustains cleanly; `STRETCH` holds pitch across 90->140 BPM tempo sweep | `NOT-RUN` |
| **AUD-05** | **Cluster Cache / SD Streaming:** Stream 4 simultaneous long stereo `.wav` stems from `/SAMPLES` while rapidly launching clips | Zero SD underrun clicks; LRU eviction stays glitch-free | `NOT-RUN` |
| **AUD-06** | **Master FX & Stutter:** Engage Stereo Delay, Freeverb Reverb, Chorus/Phaser, 2-band EQ, Sidechain ducking, and hold `STUTTER` while turning rate | All FX stay stereo-balanced and bounded; releasing `STUTTER` snaps cleanly back to running transport phase | `NOT-RUN` |
| **AUD-07** | **Audio Clip Looper & Resampling:** Arm resampling (`RECORD + PLAY`), capture 4 bars of master mix, save to `/DELUGE_DDD/SAMPLES/` | Clean WAV written inside `/DELUGE_DDD/SAMPLES/`; plays back in-sync as an Audio Clip; `/SAMPLES` untouched | `NOT-RUN` |
| **AUD-08** | **30-Minute Hardware Soak:** Run 4 active tracks (Subtractive + FM + Kit + Audio Loop) + Delay + Reverb for **30 continuous minutes** while toggling mutes, launching sections, and engaging Stutter every ~2 minutes | Zero audio dropouts/xruns, zero watchdog resets, zero memory exhaustion, stable headphone/line output throughout | `NOT-RUN` |

## 3. Hardware Telemetry Log (Fill During `T049`)
- Firmware Git SHA: `________`
- Hardware Variant: `[ ] OLED 4.1   [ ] Classic 7-Segment 4.0`
- Observed Max Audio ISR Block Time (vs 2,902 us budget): `______ us`
- Underrun / Xrun Counter after 30-min soak: `______` (must be `0`)
