// SPDX-License-Identifier: GPL-3.0-or-later
// Quint Formal Model #6: Live Clip Editing + Undo/Redo + Track Solo + RT Resample Capture
// Models src/adapters/platform/{project_editor,platform_shell_live,resample_recorder}.{hpp,cpp}.
module clip_edit_publish_rt {
  pure val MAX_UNDO: int = 8
  pure val RESAMPLE_CAP: int = 16
  pure val NUM_TRACKS: int = 3

  // Live project editor & RT shell state
  var stepMask: int              // bitmask of active steps on track 0
  var undoStack: List[int]       // previous stepMasks (bounded <= MAX_UNDO)
  var redoStack: List[int]       // redo stepMasks (bounded <= MAX_UNDO)
  var trackSolo: int -> bool     // per-track solo flag
  var trackMute: int -> bool     // per-track user mute flag
  var effMuted: int -> bool      // effective RT mute mask
  var auditions: int -> int      // active audition voices per track
  var resampleArmed: bool
  var resampleWritten: int
  var sandboxViolation: bool

  pure def anySolo(solo: int -> bool): bool =
    0.to(NUM_TRACKS - 1).exists(t => solo.get(t))

  pure def computeEffMute(solo: int -> bool, mute: int -> bool): int -> bool =
    0.to(NUM_TRACKS - 1).mapBy(t => if (anySolo(solo)) not(solo.get(t)) else mute.get(t))

  action init = all {
    stepMask' = 0,
    undoStack' = [],
    redoStack' = [],
    trackSolo' = 0.to(NUM_TRACKS - 1).mapBy(_ => false),
    trackMute' = 0.to(NUM_TRACKS - 1).mapBy(_ => false),
    effMuted' = 0.to(NUM_TRACKS - 1).mapBy(_ => false),
    auditions' = 0.to(NUM_TRACKS - 1).mapBy(_ => 0),
    resampleArmed' = false,
    resampleWritten' = 0,
    sandboxViolation' = false,
  }

  action toggleStep(bit: int): bool = {
    val nextMask = if ((stepMask / bit) % 2 == 1) stepMask - bit else stepMask + bit
    val nextUndo = if (undoStack.length() >= MAX_UNDO) undoStack.slice(1, undoStack.length()).append(stepMask)
                   else undoStack.append(stepMask)
    all {
      stepMask' = nextMask,
      undoStack' = nextUndo,
      redoStack' = [],
      trackSolo' = trackSolo,
      trackMute' = trackMute,
      effMuted' = effMuted,
      auditions' = auditions,
      resampleArmed' = resampleArmed,
      resampleWritten' = resampleWritten,
      sandboxViolation' = sandboxViolation,
    }
  }

  action undoEdit = all {
    undoStack.length() > 0,
    stepMask' = undoStack[undoStack.length() - 1],
    undoStack' = undoStack.slice(0, undoStack.length() - 1),
    redoStack' = redoStack.append(stepMask),
    trackSolo' = trackSolo,
    trackMute' = trackMute,
    effMuted' = effMuted,
    auditions' = auditions,
    resampleArmed' = resampleArmed,
    resampleWritten' = resampleWritten,
    sandboxViolation' = sandboxViolation,
  }

  action redoEdit = all {
    redoStack.length() > 0,
    stepMask' = redoStack[redoStack.length() - 1],
    redoStack' = redoStack.slice(0, redoStack.length() - 1),
    undoStack' = undoStack.append(stepMask),
    trackSolo' = trackSolo,
    trackMute' = trackMute,
    effMuted' = effMuted,
    auditions' = auditions,
    resampleArmed' = resampleArmed,
    resampleWritten' = resampleWritten,
    sandboxViolation' = sandboxViolation,
  }

  action setSolo(t: int, on: bool): bool = {
    val nextSolo = trackSolo.set(t, on)
    val nextEff = computeEffMute(nextSolo, trackMute)
    val nextAud = 0.to(NUM_TRACKS - 1).mapBy(i => if (nextEff.get(i)) 0 else auditions.get(i))
    all {
      stepMask' = stepMask,
      undoStack' = undoStack,
      redoStack' = redoStack,
      trackSolo' = nextSolo,
      trackMute' = trackMute,
      effMuted' = nextEff,
      auditions' = nextAud,
      resampleArmed' = resampleArmed,
      resampleWritten' = resampleWritten,
      sandboxViolation' = sandboxViolation,
    }
  }

  action setMute(t: int, on: bool): bool = {
    val nextMute = trackMute.set(t, on)
    val nextEff = computeEffMute(trackSolo, nextMute)
    val nextAud = 0.to(NUM_TRACKS - 1).mapBy(i => if (nextEff.get(i)) 0 else auditions.get(i))
    all {
      stepMask' = stepMask,
      undoStack' = undoStack,
      redoStack' = redoStack,
      trackSolo' = trackSolo,
      trackMute' = nextMute,
      effMuted' = nextEff,
      auditions' = nextAud,
      resampleArmed' = resampleArmed,
      resampleWritten' = resampleWritten,
      sandboxViolation' = sandboxViolation,
    }
  }

  action triggerAudition(t: int): bool = all {
    not(effMuted.get(t)),
    auditions.get(t) < 4,
    stepMask' = stepMask,
    undoStack' = undoStack,
    redoStack' = redoStack,
    trackSolo' = trackSolo,
    trackMute' = trackMute,
    effMuted' = effMuted,
    auditions' = auditions.set(t, auditions.get(t) + 1),
    resampleArmed' = resampleArmed,
    resampleWritten' = resampleWritten,
    sandboxViolation' = sandboxViolation,
  }

  action armResample = all {
    stepMask' = stepMask,
    undoStack' = undoStack,
    redoStack' = redoStack,
    trackSolo' = trackSolo,
    trackMute' = trackMute,
    effMuted' = effMuted,
    auditions' = auditions,
    resampleArmed' = true,
    resampleWritten' = 0,
    sandboxViolation' = sandboxViolation,
  }

  action captureResampleBlock(frames: int): bool = {
    val nextW = if (resampleWritten + frames >= RESAMPLE_CAP) RESAMPLE_CAP else resampleWritten + frames
    all {
      resampleArmed,
      resampleWritten' = nextW,
      resampleArmed' = nextW < RESAMPLE_CAP,
      stepMask' = stepMask,
      undoStack' = undoStack,
      redoStack' = redoStack,
      trackSolo' = trackSolo,
      trackMute' = trackMute,
      effMuted' = effMuted,
      auditions' = auditions,
      sandboxViolation' = sandboxViolation,
    }
  }

  action disarmAndFlush = all {
    resampleArmed' = false,
    resampleWritten' = resampleWritten,
    sandboxViolation' = sandboxViolation,
    stepMask' = stepMask,
    undoStack' = undoStack,
    redoStack' = redoStack,
    trackSolo' = trackSolo,
    trackMute' = trackMute,
    effMuted' = effMuted,
    auditions' = auditions,
  }

  action step = any {
    nondet bit = oneOf(Set(1, 2, 4, 8))
    toggleStep(bit),
    undoEdit,
    redoEdit,
    nondet t = oneOf(Set(0, 1, 2))
    nondet on = oneOf(Set(true, false))
    setSolo(t, on),
    nondet t = oneOf(Set(0, 1, 2))
    nondet on = oneOf(Set(true, false))
    setMute(t, on),
    nondet t = oneOf(Set(0, 1, 2))
    triggerAudition(t),
    armResample,
    nondet f = oneOf(Set(1, 2, 4))
    captureResampleBlock(f),
    disarmAndFlush,
  }

  // Invariants
  val InvUndoRedoBounded =
    undoStack.length() <= MAX_UNDO and redoStack.length() <= MAX_UNDO

  val InvMutedTrackHasNoAuditions =
    0.to(NUM_TRACKS - 1).forall(t => effMuted.get(t) implies auditions.get(t) == 0)

  val InvSoloConsistency =
    effMuted == computeEffMute(trackSolo, trackMute)

  val InvResampleBounded =
    resampleWritten >= 0 and resampleWritten <= RESAMPLE_CAP and
    (resampleWritten == RESAMPLE_CAP implies not(resampleArmed)) and
    not(sandboxViolation)

  val InvAll =
    InvUndoRedoBounded and InvMutedTrackHasNoAuditions and InvSoloConsistency and InvResampleBounded
}
