// SPDX-License-Identifier: GPL-3.0-or-later
// Formal Quint specification of RZ/A1L SCIF UART TX DMA ring handoff.
//
// Corresponds to:
//   - Legacy bug: src/deluge/drivers/uart/uart.c:167-189 (`uartFlushIfNotSending`)
//   - Fixed HAL:  src/firmware/rza1_oled/rza1_uart_dma.{hpp,cpp} (`ScifUartDmaController`)
//
// Models the exact race condition commented in legacy `uart.c`:
//   If `tx_interrupt` fires between main-loop checking `if (!txSending)` (false)
//   and setting `pendingFollowUp = true`, DMA stops with `txSending = false` while
//   unsent bytes sit orphaned in the TX ring forever (`InvNoOrphanedTxBytes` violated!).
//
// In `stepFixed` (critical section around `flushTxIfIdle`), whenever DMA goes idle
// and bytes remain buffered, either DMA is actively running OR the main loop hasn't
// flushed yet — once flushed, unsent bytes are NEVER orphaned with DMA idle!

module rza1_uart_ssi_hal {
  pure val RING_CAP = 8

  // Main-loop flush PC (models split non-atomic check vs critical section)
  type FlushPc = IdlePc | SawBusyPc

  var writePos: int
  var readPos: int
  var readPosAfterTransfer: int
  var txSending: bool
  var pendingFollowUp: bool
  var flushPc: FlushPc
  var flushedSinceEnqueue: bool

  // Hazard detector: DMA is idle, main loop completed flush, yet buffered bytes remain unsent!
  var orphanedTxBytes: bool

  action init = all {
    writePos' = 0,
    readPos' = 0,
    readPosAfterTransfer' = 0,
    txSending' = false,
    pendingFollowUp' = false,
    flushPc' = IdlePc,
    flushedSinceEnqueue' = true,
    orphanedTxBytes' = false,
  }

  pure def bufferedBytes(wp: int, rp: int): int =
    (wp - rp + RING_CAP) % RING_CAP

  // Main loop enqueues 1 byte into TX ring (when space available)
  action enqueueByte: bool = all {
    flushPc == IdlePc,
    bufferedBytes(writePos, readPos) < RING_CAP - 1,
    writePos' = (writePos + 1) % RING_CAP,
    flushedSinceEnqueue' = false,
    readPos' = readPos,
    readPosAfterTransfer' = readPosAfterTransfer,
    txSending' = txSending,
    pendingFollowUp' = pendingFollowUp,
    flushPc' = flushPc,
    orphanedTxBytes' = orphanedTxBytes,
  }

  // PRE-FIX (BUGGY) step 1: main loop reads `txSending == true` OUTSIDE critical section
  action buggyFlushReadBusy: bool = all {
    flushPc == IdlePc,
    not(flushedSinceEnqueue),
    txSending,
    flushPc' = SawBusyPc,
    writePos' = writePos,
    readPos' = readPos,
    readPosAfterTransfer' = readPosAfterTransfer,
    txSending' = txSending,
    pendingFollowUp' = pendingFollowUp,
    flushedSinceEnqueue' = flushedSinceEnqueue,
    orphanedTxBytes' = orphanedTxBytes,
  }

  // PRE-FIX (BUGGY) step 2: main loop sets `pendingFollowUp = true` AFTER ISR already finished!
  action buggyFlushSetFollowUp: bool = all {
    flushPc == SawBusyPc,
    val hasUnsent = writePos != readPos
    val orphanNow = not(txSending) and hasUnsent
    all {
      flushPc' = IdlePc,
      pendingFollowUp' = true,
      flushedSinceEnqueue' = true,
      orphanedTxBytes' = (orphanedTxBytes or orphanNow),
      writePos' = writePos,
      readPos' = readPos,
      readPosAfterTransfer' = readPosAfterTransfer,
      txSending' = txSending,
    }
  }

  // PRE-FIX (BUGGY) fast path when txSending == false
  action buggyFlushStartIdle: bool = all {
    flushPc == IdlePc,
    not(flushedSinceEnqueue),
    not(txSending),
    val hasBytes = writePos != readPosAfterTransfer
    all {
      txSending' = hasBytes,
      readPosAfterTransfer' = if (hasBytes) writePos else readPosAfterTransfer,
      pendingFollowUp' = false,
      flushedSinceEnqueue' = true,
      flushPc' = IdlePc,
      writePos' = writePos,
      readPos' = readPos,
      orphanedTxBytes' = orphanedTxBytes,
    }
  }

  // FIXED: ScifUartDmaController::flushTxIfIdle runs atomically inside ENTER_CRITICAL_SECTION()!
  action fixedFlushAtomic: bool = all {
    flushPc == IdlePc,
    not(flushedSinceEnqueue),
    if (not(txSending)) {
      val hasBytes = writePos != readPosAfterTransfer
      all {
        txSending' = hasBytes,
        readPosAfterTransfer' = if (hasBytes) writePos else readPosAfterTransfer,
        pendingFollowUp' = false,
        flushedSinceEnqueue' = true,
        orphanedTxBytes' = orphanedTxBytes,
        writePos' = writePos,
        readPos' = readPos,
        flushPc' = IdlePc,
      }
    } else all {
      pendingFollowUp' = true,
      flushedSinceEnqueue' = true,
      orphanedTxBytes' = orphanedTxBytes,
      writePos' = writePos,
      readPos' = readPos,
      readPosAfterTransfer' = readPosAfterTransfer,
      txSending' = txSending,
      flushPc' = IdlePc,
    }
  }

  // DMA TX-complete ISR (`onTxDmaCompleteIsr` / `tx_interrupt`)
  action txDmaCompleteIsr: bool = all {
    txSending,
    val nextRead = readPosAfterTransfer
    val moreBytes = writePos != nextRead
    val chainNow = pendingFollowUp and moreBytes
    val orphanNow = not(chainNow) and flushedSinceEnqueue and (flushPc == IdlePc) and (writePos != nextRead)
    all {
      readPos' = nextRead,
      readPosAfterTransfer' = if (chainNow) writePos else nextRead,
      txSending' = chainNow,
      pendingFollowUp' = false,
      orphanedTxBytes' = (orphanedTxBytes or orphanNow),
      writePos' = writePos,
      flushPc' = flushPc,
      flushedSinceEnqueue' = flushedSinceEnqueue,
    }
  }

  action stepBuggy = any {
    enqueueByte,
    buggyFlushReadBusy,
    buggyFlushSetFollowUp,
    buggyFlushStartIdle,
    txDmaCompleteIsr,
  }

  action stepFixed = any {
    enqueueByte,
    fixedFlushAtomic,
    txDmaCompleteIsr,
  }

  // =========================================================================
  // INVARIANTS
  // =========================================================================

  // After main loop finishes flushing, DMA can NEVER go idle while unsent bytes remain!
  val InvNoOrphanedTxBytes = not(orphanedTxBytes)

  // Ring pointers remain strictly in [0, RING_CAP)
  val InvRingBounded =
    writePos >= 0 and writePos < RING_CAP and
    readPos >= 0 and readPos < RING_CAP and
    readPosAfterTransfer >= 0 and readPosAfterTransfer < RING_CAP

  val InvAllFixed = InvNoOrphanedTxBytes and InvRingBounded
}
