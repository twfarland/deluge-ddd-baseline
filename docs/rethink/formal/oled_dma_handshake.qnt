// SPDX-License-Identifier: GPL-3.0-or-later
// Formal Quint specification of the RZ/A1L SSD1309 OLED double-buffer +
// PIC UART SELECT/DESELECT handshake + RSPI0 DMA ISR protocol.
//
// Corresponds to:
//   - src/firmware/rza1_oled/rza1_oled_main.cpp (refreshOledAndPadFrame, pollPicAndOledHandshake)
//   - src/deluge/drivers/oled/oled.c (enqueueOLEDFrame)
//   - src/RZA1/oled/oled_low_level.c (oledRoutine, oledSelectingComplete,
//     oledTransferComplete, oledDeselectionComplete)
//
// Models both:
//   1. `stepBuggy`: pre-fix unconditional double-buffer memcpy + enqueueOLEDFrame
//      whenever `oledDirty` is true. Exposes exact DMA tearing race (mutating
//      `oledDmaBufs[idx]` while RSPI0 DMA is actively reading `idx`!).
//   2. `stepFixed`: bus-idle gated refresh that preserves `oledDirty = true` while
//      OLED SPI DMA / queue / PIC handshake / 3ms timer is active, guaranteeing
//      zero DMA tearing, queue depth <= 1, and coalesced frame delivery.

module oled_dma_handshake {
  pure val Q_CAP = 32
  pure val MSG_NONE = 0
  pure val MSG_SELECT = 248
  pure val MSG_DESELECT = 249

  // Hardware & driver state
  var spiBusSending: bool
  var oledPendingMsg: int
  var oledWaitingMsg: int
  var oledTimerPending: bool
  var dmaActive: bool
  var dmaActiveBuf: int // -1 when idle, else 0 or 1

  // Circular pointer queue (simplified as List of buffer indices 0 or 1)
  var frameQueue: List[int]

  // Application state (rza1_oled_main.cpp)
  var oledBufIndex: int // 0 or 1
  var oledDirty: bool

  // Hazard detectors
  var dmaTearingRace: bool     // CPU wrote to oledDmaBufs[i] while dmaActiveBuf == i or i in frameQueue!
  var queueOverflow: bool      // frameQueue length exceeded capacity

  action init = all {
    spiBusSending' = false,
    oledPendingMsg' = MSG_NONE,
    oledWaitingMsg' = MSG_NONE,
    oledTimerPending' = false,
    dmaActive' = false,
    dmaActiveBuf' = -1,
    frameQueue' = List(),
    oledBufIndex' = 0,
    oledDirty' = true,
    dmaTearingRace' = false,
    queueOverflow' = false,
  }

  // UI event (encoder turn, button press, popup, periodic timer) marks OLED dirty
  action markUiDirty: bool = all {
    oledDirty' = true,
    spiBusSending' = spiBusSending,
    oledPendingMsg' = oledPendingMsg,
    oledWaitingMsg' = oledWaitingMsg,
    oledTimerPending' = oledTimerPending,
    dmaActive' = dmaActive,
    dmaActiveBuf' = dmaActiveBuf,
    frameQueue' = frameQueue,
    oledBufIndex' = oledBufIndex,
    dmaTearingRace' = dmaTearingRace,
    queueOverflow' = queueOverflow,
  }

  // Helper: check if buffer index `b` is currently queued in frameQueue
  pure def queueContains(q: List[int], b: int): bool =
    q.indices().exists(i => q[i] == b)

  // PRE-FIX: refreshOledAndPadFrame unconditionally writes oledDmaBufs[oledBufIndex]
  // and calls enqueueOLEDFrame + flips oledBufIndex ^= 1 whenever oledDirty is true!
  action buggyRefreshOled: bool = all {
    oledDirty,
    val idx = oledBufIndex
    val isInUseByDma = (dmaActive and dmaActiveBuf == idx) or queueContains(frameQueue, idx)
    val alreadyQueued = queueContains(frameQueue, idx)
    val nextQ = if (alreadyQueued or frameQueue.length() >= Q_CAP) frameQueue
                else frameQueue.append(idx)
    val startNow = not(spiBusSending) and nextQ.length() > 0
    all {
      oledDirty' = false,
      oledBufIndex' = 1 - idx,
      dmaTearingRace' = (dmaTearingRace or isInUseByDma),
      queueOverflow' = (queueOverflow or (frameQueue.length() >= Q_CAP)),
      frameQueue' = nextQ,
      spiBusSending' = if (startNow) true else spiBusSending,
      oledPendingMsg' = if (startNow) MSG_SELECT else oledPendingMsg,
      oledWaitingMsg' = oledWaitingMsg,
      oledTimerPending' = oledTimerPending,
      dmaActive' = dmaActive,
      dmaActiveBuf' = dmaActiveBuf,
    }
  }

  // FIXED: refreshOledAndPadFrame checks whether OLED SPI bus/queue/handshake is completely idle.
  // If busy, keeps oledDirty = true so the next idle main-loop pass renders the freshest state.
  action fixedRefreshOled: bool = all {
    oledDirty,
    val busBusy =
      spiBusSending or
      (frameQueue.length() > 0) or
      (oledWaitingMsg != MSG_NONE) or
      (oledPendingMsg != MSG_NONE) or
      oledTimerPending or
      dmaActive
    if (busBusy) all {
      // Defer cleanly, keeping oledDirty = true
      oledDirty' = true,
      oledBufIndex' = oledBufIndex,
      dmaTearingRace' = dmaTearingRace,
      queueOverflow' = queueOverflow,
      frameQueue' = frameQueue,
      spiBusSending' = spiBusSending,
      oledPendingMsg' = oledPendingMsg,
      oledWaitingMsg' = oledWaitingMsg,
      oledTimerPending' = oledTimerPending,
      dmaActive' = dmaActive,
      dmaActiveBuf' = dmaActiveBuf,
    } else {
      val idx = oledBufIndex
      val isInUseByDma = (dmaActive and dmaActiveBuf == idx) or queueContains(frameQueue, idx)
      all {
        oledDirty' = false,
        oledBufIndex' = 1 - idx,
        dmaTearingRace' = (dmaTearingRace or isInUseByDma),
        queueOverflow' = (queueOverflow or (frameQueue.length() >= Q_CAP)),
        frameQueue' = frameQueue.append(idx),
        spiBusSending' = true,
        oledPendingMsg' = MSG_SELECT,
        oledWaitingMsg' = oledWaitingMsg,
        oledTimerPending' = oledTimerPending,
        dmaActive' = dmaActive,
        dmaActiveBuf' = dmaActiveBuf,
      }
    }
  }

  // oledRoutine(): promotes oledPendingMsg -> oledWaitingMsg (sends SELECT/DESELECT over PIC UART)
  action oledRoutineSendPending: bool = all {
    oledPendingMsg != MSG_NONE,
    oledWaitingMsg' = oledPendingMsg,
    oledPendingMsg' = MSG_NONE,
    spiBusSending' = spiBusSending,
    oledTimerPending' = oledTimerPending,
    dmaActive' = dmaActive,
    dmaActiveBuf' = dmaActiveBuf,
    frameQueue' = frameQueue,
    oledBufIndex' = oledBufIndex,
    oledDirty' = oledDirty,
    dmaTearingRace' = dmaTearingRace,
    queueOverflow' = queueOverflow,
  }

  // PIC responds with matching SELECT or DESELECT byte -> arms 3ms timer
  action picHandshakeAck: bool = all {
    oledWaitingMsg != MSG_NONE,
    not(oledTimerPending),
    oledTimerPending' = true,
    spiBusSending' = spiBusSending,
    oledPendingMsg' = oledPendingMsg,
    oledWaitingMsg' = oledWaitingMsg,
    dmaActive' = dmaActive,
    dmaActiveBuf' = dmaActiveBuf,
    frameQueue' = frameQueue,
    oledBufIndex' = oledBufIndex,
    oledDirty' = oledDirty,
    dmaTearingRace' = dmaTearingRace,
    queueOverflow' = queueOverflow,
  }

  // 3ms timer expires -> oledLowLevelTimerCallback()
  action timerFireSelect: bool = all {
    oledTimerPending,
    oledWaitingMsg == MSG_SELECT,
    frameQueue.length() > 0,
    val bufToDma = frameQueue[0]
    all {
      oledTimerPending' = false,
      oledWaitingMsg' = MSG_NONE,
      frameQueue' = frameQueue.tail(),
      dmaActive' = true,
      dmaActiveBuf' = bufToDma,
      spiBusSending' = spiBusSending,
      oledPendingMsg' = oledPendingMsg,
      oledBufIndex' = oledBufIndex,
      oledDirty' = oledDirty,
      dmaTearingRace' = dmaTearingRace,
      queueOverflow' = queueOverflow,
    }
  }

  action timerFireDeselect: bool = all {
    oledTimerPending,
    oledWaitingMsg == MSG_DESELECT,
    val hasMore = frameQueue.length() > 0
    all {
      oledTimerPending' = false,
      oledWaitingMsg' = MSG_NONE,
      spiBusSending' = hasMore,
      oledPendingMsg' = if (hasMore) MSG_SELECT else MSG_NONE,
      dmaActive' = false,
      dmaActiveBuf' = -1,
      frameQueue' = frameQueue,
      oledBufIndex' = oledBufIndex,
      oledDirty' = oledDirty,
      dmaTearingRace' = dmaTearingRace,
      queueOverflow' = queueOverflow,
    }
  }

  // Async RSPI0 DMA completion ISR (oledTransferComplete)
  action dmaCompleteIsr: bool = all {
    dmaActive,
    val hasMore = frameQueue.length() > 0
    all {
      dmaActive' = hasMore,
      dmaActiveBuf' = if (hasMore) frameQueue[0] else -1,
      frameQueue' = if (hasMore) frameQueue.tail() else frameQueue,
      oledPendingMsg' = if (hasMore) oledPendingMsg else MSG_DESELECT,
      spiBusSending' = spiBusSending,
      oledWaitingMsg' = oledWaitingMsg,
      oledTimerPending' = oledTimerPending,
      oledBufIndex' = oledBufIndex,
      oledDirty' = oledDirty,
      dmaTearingRace' = dmaTearingRace,
      queueOverflow' = queueOverflow,
    }
  }

  action stepBuggy = any {
    markUiDirty,
    buggyRefreshOled,
    oledRoutineSendPending,
    picHandshakeAck,
    timerFireSelect,
    timerFireDeselect,
    dmaCompleteIsr,
  }

  action stepFixed = any {
    markUiDirty,
    fixedRefreshOled,
    oledRoutineSendPending,
    picHandshakeAck,
    timerFireSelect,
    timerFireDeselect,
    dmaCompleteIsr,
  }

  // =========================================================================
  // INVARIANTS
  // =========================================================================

  // 1. CPU NEVER writes into an OLED DMA buffer that is queued or actively being read by RSPI0 DMA!
  val InvNoDmaTearing = not(dmaTearingRace)

  // 2. Frame queue never overflows; in the fixed model, queue depth is strictly <= 1.
  val InvQueueBounded = not(queueOverflow) and frameQueue.length() <= 1

  // 3. Hardware protocol consistency: DMA active implies SPI bus sending.
  val InvDmaImpliesBusBusy = dmaActive implies spiBusSending

  val InvAllFixed = InvNoDmaTearing and InvQueueBounded and InvDmaImpliesBusBusy
}
