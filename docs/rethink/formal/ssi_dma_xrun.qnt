// SPDX-License-Identifier: GPL-3.0-or-later
// Formal Quint specification of SsiAudioDmaPump circular 128-frame DMA buffer
// underrun (XRUN) detection under arbitrary main-loop / SD I/O stalls.
//
// Corresponds to:
//   - src/firmware/rza1_oled/rza1_board_init.{hpp,cpp} (SsiAudioDmaPump::pump)
//
// Models both:
//   1. `stepBuggy`: pre-fix modulo-128 pointer-difference check only (`freeFrames >= 120`).
//      Exposes silent undetected lap-around XRUN when stall >= 128 frames (2.90 ms)!
//   2. `stepFixed`: combines modulo-128 pointer check with TIMER_SYSTEM_FAST elapsed-time
//      lap detector (`elapsedFrames >= BUF_FRAMES`), guaranteeing EVERY true hardware
//      underrun increments `xrunCount` and cleanly re-syncs `writePtr`.

module ssi_dma_xrun {
  pure val BUF_FRAMES = 128
  pure val MIN_RENDER = 32
  pure val MAX_RENDER = 64
  pure val XRUN_FREE_THRESHOLD = 120 // BUF_FRAMES - 8
  pure val STALL_DELTAS = Set(16, 32, 48, 64, 96, 124, 140, 200)

  // Ground-truth monotonic frame counters
  var hwDmaTotalFrames: int
  var swWrittenTotalFrames: int
  var lastPumpHwFrames: int
  var leadFrames: int // Exact tracked buffer lead ahead of DMA at last poll

  // Hardware circular pointers (mod BUF_FRAMES)
  var dmaPos: int
  var writePos: int

  // Counters
  var trueHardwareUnderruns: int
  var detectedXruns: int
  var missedUnderrun: bool

  action init = all {
    hwDmaTotalFrames' = 0,
    swWrittenTotalFrames' = BUF_FRAMES, // Buffer starts zero-filled (128 frames of lead)
    lastPumpHwFrames' = 0,
    leadFrames' = BUF_FRAMES,
    dmaPos' = 0,
    writePos' = 0,
    trueHardwareUnderruns' = 0,
    detectedXruns' = 0,
    missedUnderrun' = false,
  }

  // Hardware SSI0 DMA advances by `delta` frames while CPU runs main loop / SD I/O
  action hwDmaAdvance(delta: int): bool = {
    val nextHw = hwDmaTotalFrames + delta
    // True hardware underrun occurs if DMA catches up to or passes swWrittenTotalFrames!
    val underrunNow = nextHw > swWrittenTotalFrames
    all {
      hwDmaTotalFrames' = nextHw,
      dmaPos' = nextHw % BUF_FRAMES,
      trueHardwareUnderruns' = if (underrunNow) trueHardwareUnderruns + 1 else trueHardwareUnderruns,
      swWrittenTotalFrames' = swWrittenTotalFrames,
      lastPumpHwFrames' = lastPumpHwFrames,
      leadFrames' = leadFrames,
      writePos' = writePos,
      detectedXruns' = detectedXruns,
      missedUnderrun' = missedUnderrun,
    }
  }

  // PRE-FIX pump(): relies SOLELY on `(dmaPos - writePos) mod 128`!
  action buggyPump: bool = {
    val freeFrames = (dmaPos - writePos + BUF_FRAMES) % BUF_FRAMES
    val trueLapped = hwDmaTotalFrames > swWrittenTotalFrames
    val flaggedXrun = (freeFrames >= MIN_RENDER) and (freeFrames >= XRUN_FREE_THRESHOLD)
    val didRender = freeFrames >= MIN_RENDER
    val rendered = if (not(didRender)) 0
                   else if (freeFrames < MAX_RENDER) freeFrames
                   else MAX_RENDER
    val nextWritePos = (writePos + rendered) % BUF_FRAMES
    // If DMA truly lapped the buffer and buggyPump did NOT flag an xrun -> silent miss!
    val silentMiss = trueLapped and not(flaggedXrun)
    all {
      writePos' = nextWritePos,
      swWrittenTotalFrames' =
        if (trueLapped and didRender) hwDmaTotalFrames + rendered
        else swWrittenTotalFrames + rendered,
      detectedXruns' = if (flaggedXrun) detectedXruns + 1 else detectedXruns,
      missedUnderrun' = (missedUnderrun or silentMiss),
      lastPumpHwFrames' = hwDmaTotalFrames,
      leadFrames' = leadFrames,
      hwDmaTotalFrames' = hwDmaTotalFrames,
      dmaPos' = dmaPos,
      trueHardwareUnderruns' = trueHardwareUnderruns,
    }
  }

  // FIXED pump(): tracks exact `leadFrames` ahead of DMA and compares elapsed timer frames
  // against `leadFrames` (>= resolves the circular dmaPos == writePos full-vs-empty ambiguity!).
  action fixedPump: bool = {
    val elapsedSincePump = hwDmaTotalFrames - lastPumpHwFrames
    val timerUnderrun = elapsedSincePump >= leadFrames
    val rawFreeFrames = (dmaPos - writePos + BUF_FRAMES) % BUF_FRAMES
    val freeFrames = if (timerUnderrun) MAX_RENDER else rawFreeFrames
    val trueLapped = hwDmaTotalFrames > swWrittenTotalFrames
    val flaggedXrun = timerUnderrun or (freeFrames >= MIN_RENDER and freeFrames >= XRUN_FREE_THRESHOLD)
    val didRender = timerUnderrun or (freeFrames >= MIN_RENDER)
    val rendered = if (not(didRender)) 0
                   else if (freeFrames < MAX_RENDER) freeFrames
                   else MAX_RENDER
    val basePos = if (timerUnderrun) dmaPos else writePos
    val nextWritePos = (basePos + rendered) % BUF_FRAMES
    // Remaining exact lead ahead of DMA after this pump (always in [1, BUF_FRAMES])
    val nextLead =
      if (timerUnderrun) rendered
      else (BUF_FRAMES - rawFreeFrames) + rendered
    val silentMiss = trueLapped and not(flaggedXrun)
    all {
      writePos' = nextWritePos,
      swWrittenTotalFrames' =
        if (timerUnderrun) hwDmaTotalFrames + rendered
        else swWrittenTotalFrames + rendered,
      detectedXruns' = if (flaggedXrun) detectedXruns + 1 else detectedXruns,
      missedUnderrun' = (missedUnderrun or silentMiss),
      lastPumpHwFrames' = hwDmaTotalFrames,
      leadFrames' = nextLead,
      hwDmaTotalFrames' = hwDmaTotalFrames,
      dmaPos' = dmaPos,
      trueHardwareUnderruns' = trueHardwareUnderruns,
    }
  }

  action stepBuggy = any {
    nondet d = STALL_DELTAS.oneOf()
    hwDmaAdvance(d),
    buggyPump,
  }

  action stepFixed = any {
    nondet d = STALL_DELTAS.oneOf()
    hwDmaAdvance(d),
    fixedPump,
  }

  // =========================================================================
  // INVARIANTS
  // =========================================================================

  // Every true hardware DMA underrun MUST be detected by pump() (zero silent wraparound misses!)
  val InvNoSilentUnderrun = not(missedUnderrun)
  val InvWritePosValid = writePos >= 0 and writePos < BUF_FRAMES
  val InvAllFixed = InvNoSilentUnderrun and InvWritePosValid
}
