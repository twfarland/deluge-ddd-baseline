# Formal Concurrency & Temporal Specifications (Quint)

This directory contains executable [Quint](https://quint-lang.org/) (`.qnt`) formal specifications modeling the real-time, DMA, handshake, and storage-isolation protocols of the Deluge DDD firmware.

## Specifications

| Spec | C++ Implementation Covered | Bugs Caught & Verified Fixed |
|---|---|---|
| [tempo_audition_rt.qnt](tempo_audition_rt.qnt) | `src/adapters/platform/platform_shell.{hpp,cpp}`, `src/core/rt_step.cpp`, `src/audio/subtractive_engine.cpp` | **1.** Live `SetTempoBpmCmd` re-anchoring discarded sub-tick phase and starved `tickCursor_` under continuous tempo changes (`InvNoTempoStarvation`). **2.** `AuditionNoteOnCmd` after `tickCursor_ > 0` hardcoded `onset = 0`, failing `mapSampleEventsInto` (`InvNoEventMappingErrors`). **3.** Duplicate audition On, stray Off, and `Stop`/`Mute`/`NoPresses` caused voice-engine errors or stuck audition voices (`InvNoVoiceEngineErrors`, `InvTrackedMatchesEngine`). |
| [oled_dma_handshake.qnt](oled_dma_handshake.qnt) | `src/firmware/rza1_oled/rza1_oled_main.cpp`, `src/deluge/drivers/oled/oled.c`, `src/RZA1/oled/oled_low_level.c` | **4.** Unconditional double-buffer `memcpy` + `enqueueOLEDFrame` on `oledDirty` raced with in-flight RSPI0 DMA transfers (`InvNoDmaTearing`). Fixed via `isOledDmaBusIdle()` gate preserving `oledDirty` for coalesced delivery (`InvQueueBounded`). |
| [ssi_dma_xrun.qnt](ssi_dma_xrun.qnt) | `src/firmware/rza1_oled/rza1_board_init.{hpp,cpp}` | **5.** Pure modulo-128 pointer difference missed buffer wraparound underruns on stalls `>= 128` frames (`>= 2.90 ms`) and partial-lead stalls (`InvNoSilentUnderrun`). Fixed via `TIMER_SYSTEM_FAST` + exact `leadFrames_` tracking. |
| [sd_sandbox_isolation.qnt](sd_sandbox_isolation.qnt) | `src/adapters/platform/sd_safety.{hpp,cpp}`, `src/firmware/rza1_oled/fatfs_sandbox_storage.{hpp,cpp}`, `src/firmware/rza1_oled/rza1_bsp_shims.c` | Verified `InvUserFoldersNeverMutated`, `InvAllWritesInsideSandbox`, `InvNoWriteWhileEjected`, and `InvNoReentrantAudioPump` under adversarial paths, card eject/reinsert ISRs, and nested `routineForSD()` calls. |
| [rza1_uart_ssi_hal.qnt](rza1_uart_ssi_hal.qnt) | `src/firmware/rza1_oled/rza1_uart_dma.{hpp,cpp}` (replacing legacy `src/deluge/drivers/uart/uart.c`) | **6.** Reproduces the legacy `uart.c` unguarded `txSending`/`shouldDoConsecutiveTransferAfter` race that orphaned TX bytes when DMA ISR fired mid-flush (`InvNoOrphanedTxBytes`), and verifies our critical-section-protected `ScifUartDmaController` eliminates it. |
| [clip_edit_publish_rt.qnt](clip_edit_publish_rt.qnt) | `src/adapters/platform/{project_editor,platform_shell_live,resample_recorder}.{hpp,cpp}` | **7.** Verifies bounded undo/redo stack (`InvUndoRedoBounded`), solo/mute audition release consistency with zero stuck voices (`InvMutedTrackHasNoAuditions`, `InvSoloConsistency`), and bounded RT stereo resample capture (`InvResampleBounded`). |
| [automation_arranger_usb_rt.qnt](automation_arranger_usb_rt.qnt) | `src/adapters/platform/{live_automation_arranger,resample_recorder}.{hpp,cpp}`, `src/firmware/rza1_oled/{rza1_hw_telemetry,rza1_usb_midi}.{hpp,cpp}` | **8.** Verifies bounded zero-alloc RT automation lane (`InvAutomationBounded`), non-overlapping Session→Arranger spans (`InvArrangerNonOverlapping`), bounded audio overdubbing (`InvOverdubBounded`), clamped trigger-clock BPM (`InvTriggerClockBpmBounded`), and bounded USB-MIDI RX/TX rings (`InvUsbMidiRingsBounded`). |

## Running Quint Verification

Requires Node.js (`npx --yes @informalsystems/quint`, tested with `0.35.0`).

```powershell
# Typecheck all 7 specs
foreach ($f in @("tempo_audition_rt.qnt","oled_dma_handshake.qnt","ssi_dma_xrun.qnt","sd_sandbox_isolation.qnt","rza1_uart_ssi_hal.qnt","clip_edit_publish_rt.qnt","automation_arranger_usb_rt.qnt")) {
  npx --yes @informalsystems/quint typecheck "docs/rethink/formal/$f"
}

# Verify all 7 fixed models (5,000 randomized traces x 100 steps each = 35,000 traces / 3.5M transitions)
npx --yes @informalsystems/quint run docs/rethink/formal/tempo_audition_rt.qnt --init=init --step=stepFixed --invariant=InvAllFixed --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/oled_dma_handshake.qnt --init=init --step=stepFixed --invariant=InvAllFixed --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/ssi_dma_xrun.qnt --init=init --step=stepFixed --invariant=InvAllFixed --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/sd_sandbox_isolation.qnt --init=init --step=step --invariant=InvAll --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/rza1_uart_ssi_hal.qnt --init=init --step=stepFixed --invariant=InvAllFixed --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/clip_edit_publish_rt.qnt --init=init --step=step --invariant=InvAll --max-samples=5000 --max-steps=100
npx --yes @informalsystems/quint run docs/rethink/formal/automation_arranger_usb_rt.qnt --init=init --step=step --invariant=InvAll --max-samples=5000 --max-steps=100
```

To reproduce the original pre-fix bugs as counterexamples, run with `--step=stepBuggy` and the individual bug invariants (`InvNoTempoStarvation`, `InvNoEventMappingErrors`, `InvNoVoiceEngineErrors`, `InvNoDmaTearing`, `InvNoSilentUnderrun`).
