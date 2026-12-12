// SPDX-License-Identifier: GPL-3.0-or-later
// Quint Formal Model #7: RT Gold-Knob Automation + Session->Arranger Recording +
// Audio Overdubbing + Trigger Clock BPM Follower + USB-MIDI 1.0 Device Rings.
// Models src/adapters/platform/{live_automation_arranger,resample_recorder}.{hpp,cpp}
// and src/firmware/rza1_oled/{rza1_hw_telemetry,rza1_usb_midi}.{hpp,cpp}.
module automation_arranger_usb_rt {
  pure val AUTO_CAP: int = 8
  pure val OVERDUB_CAP: int = 16
  pure val USB_CAP: int = 8

  // RT Automation Lane state
  var autoCount: int
  var autoCursor: int

  // Session -> Arranger Recorder state
  var arrRecording: bool
  var arrLastTick: int
  var arrRegionEnds: List[int]
  var arrOverlapFault: bool

  // Audio Overdubbing state
  var overdubWritten: int

  // Trigger Clock In BPM follower state
  var trigIntervals: int
  var trigBpm: int

  // USB-MIDI Device RX/TX ring state
  var usbRxCount: int
  var usbTxCount: int
  var usbConfigured: bool

  action init = all {
    autoCount' = 0,
    autoCursor' = 0,
    arrRecording' = false,
    arrLastTick' = 0,
    arrRegionEnds' = [],
    arrOverlapFault' = false,
    overdubWritten' = 0,
    trigIntervals' = 0,
    trigBpm' = 120,
    usbRxCount' = 0,
    usbTxCount' = 0,
    usbConfigured' = false,
  }

  action recordAutoPoint = {
    val nextCount = if (autoCount < AUTO_CAP) autoCount + 1 else AUTO_CAP
    val nextCur = if (autoCount < AUTO_CAP) autoCursor else (autoCursor + 1) % AUTO_CAP
    all {
      autoCount' = nextCount,
      autoCursor' = nextCur,
      arrRecording' = arrRecording,
      arrLastTick' = arrLastTick,
      arrRegionEnds' = arrRegionEnds,
      arrOverlapFault' = arrOverlapFault,
      overdubWritten' = overdubWritten,
      trigIntervals' = trigIntervals,
      trigBpm' = trigBpm,
      usbRxCount' = usbRxCount,
      usbTxCount' = usbTxCount,
      usbConfigured' = usbConfigured,
    }
  }

  action clearAutoLane = all {
    autoCount' = 0,
    autoCursor' = 0,
    arrRecording' = arrRecording,
    arrLastTick' = arrLastTick,
    arrRegionEnds' = arrRegionEnds,
    arrOverlapFault' = arrOverlapFault,
    overdubWritten' = overdubWritten,
    trigIntervals' = trigIntervals,
    trigBpm' = trigBpm,
    usbRxCount' = usbRxCount,
    usbTxCount' = usbTxCount,
    usbConfigured' = usbConfigured,
  }

  action startArrangerRec(startTick: int): bool = all {
    startTick >= 0,
    arrRecording' = true,
    arrLastTick' = startTick,
    arrRegionEnds' = [],
    arrOverlapFault' = false,
    autoCount' = autoCount,
    autoCursor' = autoCursor,
    overdubWritten' = overdubWritten,
    trigIntervals' = trigIntervals,
    trigBpm' = trigBpm,
    usbRxCount' = usbRxCount,
    usbTxCount' = usbTxCount,
    usbConfigured' = usbConfigured,
  }

  action switchArrangerSection(delta: int): bool = {
    val nextTick = arrLastTick + delta
    val prevEnd = if (arrRegionEnds.length() > 0) arrRegionEnds[arrRegionEnds.length() - 1] else 0
    val nextFault = arrOverlapFault or (arrRegionEnds.length() > 0 and arrLastTick < prevEnd)
    val nextEnds = if (delta > 0) arrRegionEnds.append(nextTick) else arrRegionEnds
    all {
      arrRecording,
      delta >= 0,
      arrLastTick' = nextTick,
      arrRegionEnds' = nextEnds,
      arrOverlapFault' = nextFault,
      arrRecording' = arrRecording,
      autoCount' = autoCount,
      autoCursor' = autoCursor,
      overdubWritten' = overdubWritten,
      trigIntervals' = trigIntervals,
      trigBpm' = trigBpm,
      usbRxCount' = usbRxCount,
      usbTxCount' = usbTxCount,
      usbConfigured' = usbConfigured,
    }
  }

  action stopArrangerRec(delta: int): bool = {
    val endTick = arrLastTick + delta
    val nextEnds = if (delta > 0) arrRegionEnds.append(endTick) else arrRegionEnds
    all {
      arrRecording,
      delta >= 0,
      arrRecording' = false,
      arrLastTick' = endTick,
      arrRegionEnds' = nextEnds,
      arrOverlapFault' = arrOverlapFault,
      autoCount' = autoCount,
      autoCursor' = autoCursor,
      overdubWritten' = overdubWritten,
      trigIntervals' = trigIntervals,
      trigBpm' = trigBpm,
      usbRxCount' = usbRxCount,
      usbTxCount' = usbTxCount,
      usbConfigured' = usbConfigured,
    }
  }

  action overdubBlock(startFrame: int, len: int): bool = {
    val endPos = if (startFrame >= OVERDUB_CAP) overdubWritten
                 else if (startFrame + len > OVERDUB_CAP) OVERDUB_CAP
                 else startFrame + len
    val nextW = if (endPos > overdubWritten) endPos else overdubWritten
    all {
      overdubWritten' = nextW,
      autoCount' = autoCount,
      autoCursor' = autoCursor,
      arrRecording' = arrRecording,
      arrLastTick' = arrLastTick,
      arrRegionEnds' = arrRegionEnds,
      arrOverlapFault' = arrOverlapFault,
      trigIntervals' = trigIntervals,
      trigBpm' = trigBpm,
      usbRxCount' = usbRxCount,
      usbTxCount' = usbTxCount,
      usbConfigured' = usbConfigured,
    }
  }

  action trigClockPulse(rawBpm: int): bool = {
    val clamped = if (rawBpm < 20) 20 else if (rawBpm > 300) 300 else rawBpm
    val nextCnt = if (trigIntervals < 4) trigIntervals + 1 else 4
    all {
      trigIntervals' = nextCnt,
      trigBpm' = clamped,
      autoCount' = autoCount,
      autoCursor' = autoCursor,
      arrRecording' = arrRecording,
      arrLastTick' = arrLastTick,
      arrRegionEnds' = arrRegionEnds,
      arrOverlapFault' = arrOverlapFault,
      overdubWritten' = overdubWritten,
      usbRxCount' = usbRxCount,
      usbTxCount' = usbTxCount,
      usbConfigured' = usbConfigured,
    }
  }

  action usbPushRx = all {
    usbRxCount' = if (usbRxCount < USB_CAP) usbRxCount + 1 else usbRxCount,
    usbTxCount' = usbTxCount,
    usbConfigured' = usbConfigured,
    autoCount' = autoCount,
    autoCursor' = autoCursor,
    arrRecording' = arrRecording,
    arrLastTick' = arrLastTick,
    arrRegionEnds' = arrRegionEnds,
    arrOverlapFault' = arrOverlapFault,
    overdubWritten' = overdubWritten,
    trigIntervals' = trigIntervals,
    trigBpm' = trigBpm,
  }

  action usbPopRx = all {
    usbRxCount' = if (usbRxCount > 0) usbRxCount - 1 else 0,
    usbTxCount' = usbTxCount,
    usbConfigured' = usbConfigured,
    autoCount' = autoCount,
    autoCursor' = autoCursor,
    arrRecording' = arrRecording,
    arrLastTick' = arrLastTick,
    arrRegionEnds' = arrRegionEnds,
    arrOverlapFault' = arrOverlapFault,
    overdubWritten' = overdubWritten,
    trigIntervals' = trigIntervals,
    trigBpm' = trigBpm,
  }

  action usbEnqueueTx = all {
    usbTxCount' = if (usbTxCount < USB_CAP) usbTxCount + 1 else usbTxCount,
    usbRxCount' = usbRxCount,
    usbConfigured' = usbConfigured,
    autoCount' = autoCount,
    autoCursor' = autoCursor,
    arrRecording' = arrRecording,
    arrLastTick' = arrLastTick,
    arrRegionEnds' = arrRegionEnds,
    arrOverlapFault' = arrOverlapFault,
    overdubWritten' = overdubWritten,
    trigIntervals' = trigIntervals,
    trigBpm' = trigBpm,
  }

  action usbServicePipes(cfg: bool): bool = {
    val drained = if (not(cfg)) usbTxCount else if (usbTxCount >= 4) usbTxCount - 4 else 0
    all {
      usbConfigured' = cfg,
      usbTxCount' = drained,
      usbRxCount' = usbRxCount,
      autoCount' = autoCount,
      autoCursor' = autoCursor,
      arrRecording' = arrRecording,
      arrLastTick' = arrLastTick,
      arrRegionEnds' = arrRegionEnds,
      arrOverlapFault' = arrOverlapFault,
      overdubWritten' = overdubWritten,
      trigIntervals' = trigIntervals,
      trigBpm' = trigBpm,
    }
  }

  action step = any {
    recordAutoPoint,
    clearAutoLane,
    nondet st = oneOf(Set(0, 24, 96))
    startArrangerRec(st),
    nondet dt = oneOf(Set(0, 12, 24, 48))
    switchArrangerSection(dt),
    nondet dt = oneOf(Set(0, 24, 96))
    stopArrangerRec(dt),
    nondet sf = oneOf(Set(0, 4, 12, 20))
    nondet ln = oneOf(Set(2, 4, 8))
    overdubBlock(sf, ln),
    nondet bpm = oneOf(Set(5, 60, 120, 145, 400))
    trigClockPulse(bpm),
    usbPushRx,
    usbPopRx,
    usbEnqueueTx,
    nondet cfg = oneOf(Set(false, true))
    usbServicePipes(cfg),
  }

  val InvAutomationBounded =
    autoCount >= 0 and autoCount <= AUTO_CAP and autoCursor >= 0 and autoCursor < AUTO_CAP

  val InvArrangerNonOverlapping =
    not(arrOverlapFault) and arrLastTick >= 0

  val InvOverdubBounded =
    overdubWritten >= 0 and overdubWritten <= OVERDUB_CAP

  val InvTriggerClockBpmBounded =
    trigIntervals >= 0 and trigIntervals <= 4 and trigBpm >= 20 and trigBpm <= 300

  val InvUsbMidiRingsBounded =
    usbRxCount >= 0 and usbRxCount <= USB_CAP and usbTxCount >= 0 and usbTxCount <= USB_CAP

  val InvAll =
    InvAutomationBounded and InvArrangerNonOverlapping and InvOverdubBounded and
    InvTriggerClockBpmBounded and InvUsbMidiRingsBounded
}
