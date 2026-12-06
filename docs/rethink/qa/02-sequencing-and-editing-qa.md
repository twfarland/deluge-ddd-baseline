# Manual QA 02 — Original 4.x Sequencing, Gestures, Conditions, and Undo/Redo

> **Target layer:** Layer 5 (`T049`).
> **Behavioral references:** `CORE-001`..`CORE-014`, `CORE-017`, `CORE-023`..`CORE-026`, `P009` (clip multiply), `P012` (quick-tap vs hold).

## 1. Objectives
Validate that original Synthstrom official 4.x musical editing and live-performance semantics match the DDD core on physical pads and encoders:
- Quick-tap vs hold note entry (`P012`) and cross-screen interval capture.
- Clip length doubling/multiplying (`P009`) and zoom/scroll projection.
- Drone sustain (full-length wrapped note without retrigger).
- Correlated probability groups (same-column / same-group latching) and Iteration `A of B`.
- Quantized Section launching, Arranger playback, Scale/Triplet modes, and Undo/Redo.

## 2. Test Checklist

| ID | Official 4.x Gesture / Scenario | Expected Musical & Visual Behavior | Result |
| --- | --- | --- | --- |
| **SEQ-01** | **Quick-tap vs Hold (`P012`):** Tap pad `(0,3)` briefly; then hold `(4,3)` and tap `(7,3)` | Pad `(0,3)` creates a 1-step finite note; hold+tap creates a 4-step note spanning steps 4..7; tapping `(0,3)` again deletes it | `NOT-RUN` |
| **SEQ-02** | **Cross-screen interval:** Hold pad `(14,3)` on screen 1, scroll `X` right to screen 2, tap `(2,3)` | Creates a single continuous note spanning from step 14 into screen 2 step 18 (verified by continuous audition & green tail) | `NOT-RUN` |
| **SEQ-03** | **Drone sustain:** Create a note filling the entire clip length (hold step 0 + tap final step / extend past wrap) | Plays continuously across loop wrap with **zero retrigger click** until clip stops or note is deleted | `NOT-RUN` |
| **SEQ-04** | **Clip multiply (`P009`):** Author 1-bar pattern, press `SHIFT + X-SCROLL` (double length) | Clip doubles to 2 bars; all notes, velocities, and conditions duplicate cleanly into bar 2 | `NOT-RUN` |
| **SEQ-05** | **Correlated probability:** Place two notes at step 0 (`C4` and `E4`), set both to `50%` (correlated/latched) | Across 16 loop passes, either **both** notes sound together or **neither** sounds (never split); dot/latch behavior matches 4.x | `NOT-RUN` |
| **SEQ-06** | **Iteration (`1 of 2`, `2 of 4`):** Set note on step 12 to `2 of 2` | Sounds strictly on passes 2, 4, 6, 8 and stays silent on odd passes | `NOT-RUN` |
| **SEQ-07** | **Live edit while playing:** Add/delete notes, transpose row, and adjust velocity while transport runs at 128 BPM | Zero audio glitch, zero stuck voices when deleting a currently-sounding note, immediate audible update | `NOT-RUN` |
| **SEQ-08** | **Section launch & mute:** Author Section 0 (A) and Section 1 (B); trigger Section 1 mid-bar; mute/unmute Track 1 mid-note | Section 1 launches cleanly on bar boundary; muting Track 1 releases active voices immediately with zero hung notes | `NOT-RUN` |
| **SEQ-09** | **Scale & Triplets:** Enable Minor scale + Triplet view (`SHIFT + SCALE` / `TRIPLET`) | Grid hides non-scale rows and displays 12-column triplet grid; notes align cleanly to triplet ticks | `NOT-RUN` |
| **SEQ-10** | **Undo / Redo:** Perform 5 edits (add note, change length, delete note, double clip, edit velocity), press `BACK/UNDO` 5x then `SHIFT+UNDO` (Redo) 5x | Exact state restores step-by-step both backwards and forwards with zero audio dropout or hung voice | `NOT-RUN` |

## 3. Sign-Off Notes
- Record any difference vs official 4.1.4 manual behavior (cite manual section/page) before closing `T049`.
