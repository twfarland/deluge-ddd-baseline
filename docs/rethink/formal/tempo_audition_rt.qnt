// SPDX-License-Identifier: GPL-3.0-or-later
// Formal Quint specification of DelugeApplicationShell RT audio block +
// SPSC command handoff + live tempo phase accumulator + audition voice protocol.
//
// Corresponds to:
//   - src/adapters/platform/platform_shell.{hpp,cpp}
//   - src/core/rt_step.cpp (mapSampleEventsInto)
//   - src/audio/subtractive_engine.cpp (applyEvent)
//
// Models both:
//   1. `stepBuggy`: pre-fix re-anchoring tempo clock & untracked audition (onset=0,
//      no duplicate/stray guard, no release on Stop/Mute/NoPresses).
//   2. `stepFixed`: fixed-denominator sub-tick phase accumulator & tracked audition
//      slot table with monotonic activation IDs and auto-release on Stop/Mute/NoPresses.

module tempo_audition_rt {
  // Constants scaled faithfully to 44.1 kHz, 24 PPQN, 128-frame hardware block.
  pure val SAMPLE_RATE = 44100
  pure val TPQN = 24
  pure val BLOCK_FRAMES = 128
  pure val SAMPLES_PER_MIN = 60 * SAMPLE_RATE // 2,646,000
  pure val PITCHES = Set(60, 64, 67)
  pure val BPMS = Set(60, 120, 125, 180)
  pure val MAX_CONSECUTIVE_ZERO_TICK_BLOCKS = 20 // At >= 60 BPM, 1 tick <= 1838 frames = 15 blocks

  type AuditionSlot = {
    active: bool,
    activationId: int,
    onsetTick: int
  }

  // State variables
  var playing: bool
  var muted: bool
  var bpm: int
  var sampleCursor: int
  var tickCursor: int

  // Pre-fix clock anchor
  var clockTickOrigin: int
  var clockSampleOrigin: int

  // Fixed sub-tick exact phase numerator in [0, SAMPLES_PER_MIN)
  var tickPhaseNum: int

  // Liveness monitor: consecutive blocks rendered without advancing tickCursor
  var blocksSinceTickAdvance: int

  // Audition & voice engine state (per pitch in PITCHES)
  var nextActivationId: int
  var trackedAuditions: int -> AuditionSlot
  var engineVoices: int -> Set[int] // pitch -> set of active activationIds in DSP voice engine

  // Protocol error flags (must remain false in fixed system!)
  var mapSampleEventError: bool
  var voiceEngineError: bool

  pure def framesToTickFloor(frames: int, curBpm: int): int =
    (frames * curBpm * TPQN) / SAMPLES_PER_MIN

  action init = all {
    playing' = true,
    muted' = false,
    bpm' = 120,
    sampleCursor' = 0,
    tickCursor' = 0,
    clockTickOrigin' = 0,
    clockSampleOrigin' = 0,
    tickPhaseNum' = 0,
    blocksSinceTickAdvance' = 0,
    nextActivationId' = 100,
    trackedAuditions' = PITCHES.mapBy(_ => { active: false, activationId: 0, onsetTick: 0 }),
    engineVoices' = PITCHES.mapBy(_ => Set()),
    mapSampleEventError' = false,
    voiceEngineError' = false,
  }

  // =========================================================================
  // PRE-FIX (BUGGY) ACTIONS — reproduce exact bugs found in platform_shell.cpp
  // =========================================================================

  action buggySetTempo(nextBpm: int): bool = all {
    // Re-anchors sampleOrigin/tickOrigin, discarding sub-tick phase progress!
    bpm' = nextBpm,
    clockTickOrigin' = tickCursor,
    clockSampleOrigin' = sampleCursor,
    playing' = playing,
    muted' = muted,
    sampleCursor' = sampleCursor,
    tickCursor' = tickCursor,
    tickPhaseNum' = tickPhaseNum,
    blocksSinceTickAdvance' = blocksSinceTickAdvance,
    nextActivationId' = nextActivationId,
    trackedAuditions' = trackedAuditions,
    engineVoices' = engineVoices,
    mapSampleEventError' = mapSampleEventError,
    voiceEngineError' = voiceEngineError,
  }

  action buggyProcessAudioBlock: bool = {
    val endFrame = sampleCursor + BLOCK_FRAMES
    val relFrames = if (endFrame >= clockSampleOrigin) endFrame - clockSampleOrigin else 0
    val rawEndTick = clockTickOrigin + framesToTickFloor(relFrames, bpm)
    val endTick = if (rawEndTick > tickCursor) rawEndTick else tickCursor
    val advanced = endTick > tickCursor
    all {
      sampleCursor' = endFrame,
      tickCursor' = endTick,
      blocksSinceTickAdvance' = if (advanced) 0 else blocksSinceTickAdvance + 1,
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      nextActivationId' = nextActivationId,
      trackedAuditions' = trackedAuditions,
      engineVoices' = engineVoices,
      mapSampleEventError' = mapSampleEventError,
      voiceEngineError' = voiceEngineError,
    }
  }

  action buggyAuditionOn(p: int): bool = {
    // Pre-fix bug: synthetic activation = 1000 + p, onset hardcoded to 0!
    val actId = 1000 + p
    val onsetErr = (0 != tickCursor) // mapSampleEventsInto rejects On when onset != tick!
    val dupErr = engineVoices.get(p).contains(actId)
    all {
      mapSampleEventError' = (mapSampleEventError or onsetErr),
      voiceEngineError' = (voiceEngineError or dupErr),
      engineVoices' = if (not(onsetErr) and not(dupErr))
                        engineVoices.set(p, engineVoices.get(p).union(Set(actId)))
                      else engineVoices,
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
      nextActivationId' = nextActivationId,
      trackedAuditions' = trackedAuditions,
    }
  }

  action buggyAuditionOff(p: int): bool = {
    val actId = 1000 + p
    val missingErr = not(engineVoices.get(p).contains(actId))
    all {
      voiceEngineError' = (voiceEngineError or missingErr),
      engineVoices' = engineVoices.set(p, engineVoices.get(p).exclude(Set(actId))),
      mapSampleEventError' = mapSampleEventError,
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
      nextActivationId' = nextActivationId,
      trackedAuditions' = trackedAuditions,
    }
  }

  action buggyStopTransport: bool = all {
    // Pre-fix bug: StopTransport does NOT release active audition voices!
    playing' = false,
    muted' = muted,
    bpm' = bpm,
    sampleCursor' = sampleCursor,
    tickCursor' = tickCursor,
    clockTickOrigin' = clockTickOrigin,
    clockSampleOrigin' = clockSampleOrigin,
    tickPhaseNum' = tickPhaseNum,
    blocksSinceTickAdvance' = blocksSinceTickAdvance,
    nextActivationId' = nextActivationId,
    trackedAuditions' = trackedAuditions,
    engineVoices' = engineVoices,
    mapSampleEventError' = mapSampleEventError,
    voiceEngineError' = voiceEngineError,
  }

  action buggySetMute(m: bool): bool = all {
    // Pre-fix bug: SetTrackMute(true) does NOT release active audition voices!
    muted' = m,
    playing' = playing,
    bpm' = bpm,
    sampleCursor' = sampleCursor,
    tickCursor' = tickCursor,
    clockTickOrigin' = clockTickOrigin,
    clockSampleOrigin' = clockSampleOrigin,
    tickPhaseNum' = tickPhaseNum,
    blocksSinceTickAdvance' = blocksSinceTickAdvance,
    nextActivationId' = nextActivationId,
    trackedAuditions' = trackedAuditions,
    engineVoices' = engineVoices,
    mapSampleEventError' = mapSampleEventError,
    voiceEngineError' = voiceEngineError,
  }

  action stepBuggy = any {
    nondet nextBpm = BPMS.oneOf()
    buggySetTempo(nextBpm),
    buggyProcessAudioBlock,
    nondet p = PITCHES.oneOf()
    buggyAuditionOn(p),
    nondet p = PITCHES.oneOf()
    buggyAuditionOff(p),
    buggyStopTransport,
    nondet m = Set(true, false).oneOf()
    buggySetMute(m),
  }

  // =========================================================================
  // FIXED ACTIONS — exact sub-tick phase accumulator & tracked audition table
  // =========================================================================

  action fixedSetTempo(nextBpm: int): bool = all {
    // Fixed: tickPhaseNum_ already uses constant denominator SAMPLES_PER_MIN,
    // so changing BPM preserves 100% of sub-tick phase progress!
    bpm' = nextBpm,
    playing' = playing,
    muted' = muted,
    sampleCursor' = sampleCursor,
    tickCursor' = tickCursor,
    clockTickOrigin' = clockTickOrigin,
    clockSampleOrigin' = clockSampleOrigin,
    tickPhaseNum' = tickPhaseNum,
    blocksSinceTickAdvance' = blocksSinceTickAdvance,
    nextActivationId' = nextActivationId,
    trackedAuditions' = trackedAuditions,
    engineVoices' = engineVoices,
    mapSampleEventError' = mapSampleEventError,
    voiceEngineError' = voiceEngineError,
  }

  action fixedProcessAudioBlock: bool = {
    val endFrame = sampleCursor + BLOCK_FRAMES
    val accum = tickPhaseNum + BLOCK_FRAMES * bpm * TPQN
    val tickDelta = accum / SAMPLES_PER_MIN
    val nextRem = accum % SAMPLES_PER_MIN
    val endTick = tickCursor + tickDelta
    val advanced = tickDelta > 0
    all {
      sampleCursor' = endFrame,
      tickCursor' = endTick,
      clockTickOrigin' = tickCursor,
      clockSampleOrigin' = sampleCursor,
      tickPhaseNum' = nextRem,
      blocksSinceTickAdvance' = if (advanced) 0 else blocksSinceTickAdvance + 1,
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      nextActivationId' = nextActivationId,
      trackedAuditions' = trackedAuditions,
      engineVoices' = engineVoices,
      mapSampleEventError' = mapSampleEventError,
      voiceEngineError' = voiceEngineError,
    }
  }

  action fixedAuditionOn(p: int): bool = {
    val prev = trackedAuditions.get(p)
    val newActId = nextActivationId + 1
    // If pitch already held, release previous activation cleanly first
    val afterRelease =
      if (prev.active) engineVoices.get(p).exclude(Set(prev.activationId))
      else engineVoices.get(p)
    val releaseMissingErr = prev.active and not(engineVoices.get(p).contains(prev.activationId))
    val dupErr = afterRelease.contains(newActId)
    // Onset is always stamped to current tickCursor -> mapSampleEventsInto ALWAYS succeeds!
    val onsetErr = false
    val nextVoices = afterRelease.union(Set(newActId))
    all {
      nextActivationId' = newActId,
      trackedAuditions' = trackedAuditions.set(p, {
        active: true,
        activationId: newActId,
        onsetTick: tickCursor
      }),
      engineVoices' = engineVoices.set(p, nextVoices),
      mapSampleEventError' = (mapSampleEventError or onsetErr),
      voiceEngineError' = (voiceEngineError or releaseMissingErr or dupErr),
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
    }
  }

  action fixedAuditionOff(p: int): bool = {
    val prev = trackedAuditions.get(p)
    // Stray Off when not active is a clean no-op!
    val missingErr = prev.active and not(engineVoices.get(p).contains(prev.activationId))
    val onsetOrderErr = prev.active and (prev.onsetTick > tickCursor)
    all {
      trackedAuditions' =
        if (prev.active) trackedAuditions.set(p, { active: false, activationId: 0, onsetTick: 0 })
        else trackedAuditions,
      engineVoices' =
        if (prev.active) engineVoices.set(p, engineVoices.get(p).exclude(Set(prev.activationId)))
        else engineVoices,
      mapSampleEventError' = (mapSampleEventError or onsetOrderErr),
      voiceEngineError' = (voiceEngineError or missingErr),
      playing' = playing,
      muted' = muted,
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
      nextActivationId' = nextActivationId,
    }
  }

  action releaseAllAuditions(nextPlaying: bool, nextMuted: bool): bool = {
    val missingErr = PITCHES.exists(p =>
      trackedAuditions.get(p).active and
      not(engineVoices.get(p).contains(trackedAuditions.get(p).activationId))
    )
    val onsetOrderErr = PITCHES.exists(p =>
      trackedAuditions.get(p).active and
      (trackedAuditions.get(p).onsetTick > tickCursor)
    )
    all {
      playing' = nextPlaying,
      muted' = nextMuted,
      trackedAuditions' = PITCHES.mapBy(_ => { active: false, activationId: 0, onsetTick: 0 }),
      engineVoices' = PITCHES.mapBy(p =>
        if (trackedAuditions.get(p).active)
          engineVoices.get(p).exclude(Set(trackedAuditions.get(p).activationId))
        else engineVoices.get(p)
      ),
      mapSampleEventError' = (mapSampleEventError or onsetOrderErr),
      voiceEngineError' = (voiceEngineError or missingErr),
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
      nextActivationId' = nextActivationId,
    }
  }

  action fixedStopTransport: bool = releaseAllAuditions(false, muted)
  action fixedStartTransport: bool = all {
    playing' = true,
    muted' = muted,
    bpm' = bpm,
    sampleCursor' = sampleCursor,
    tickCursor' = tickCursor,
    clockTickOrigin' = clockTickOrigin,
    clockSampleOrigin' = clockSampleOrigin,
    tickPhaseNum' = tickPhaseNum,
    blocksSinceTickAdvance' = blocksSinceTickAdvance,
    nextActivationId' = nextActivationId,
    trackedAuditions' = trackedAuditions,
    engineVoices' = engineVoices,
    mapSampleEventError' = mapSampleEventError,
    voiceEngineError' = voiceEngineError,
  }
  action fixedSetMute(m: bool): bool =
    if (m) releaseAllAuditions(playing, true)
    else all {
      muted' = false,
      playing' = playing,
      bpm' = bpm,
      sampleCursor' = sampleCursor,
      tickCursor' = tickCursor,
      clockTickOrigin' = clockTickOrigin,
      clockSampleOrigin' = clockSampleOrigin,
      tickPhaseNum' = tickPhaseNum,
      blocksSinceTickAdvance' = blocksSinceTickAdvance,
      nextActivationId' = nextActivationId,
      trackedAuditions' = trackedAuditions,
      engineVoices' = engineVoices,
      mapSampleEventError' = mapSampleEventError,
      voiceEngineError' = voiceEngineError,
    }
  action fixedPicNoPresses: bool = releaseAllAuditions(playing, muted)

  action stepFixed = any {
    nondet nextBpm = BPMS.oneOf()
    fixedSetTempo(nextBpm),
    fixedProcessAudioBlock,
    nondet p = PITCHES.oneOf()
    fixedAuditionOn(p),
    nondet p = PITCHES.oneOf()
    fixedAuditionOff(p),
    fixedStopTransport,
    fixedStartTransport,
    nondet m = Set(true, false).oneOf()
    fixedSetMute(m),
    fixedPicNoPresses,
  }

  // =========================================================================
  // INVARIANTS
  // =========================================================================

  // 1. Bounded temporal liveness: tickCursor cannot stall indefinitely even under continuous BPM changes.
  val InvNoTempoStarvation = blocksSinceTickAdvance <= MAX_CONSECUTIVE_ZERO_TICK_BLOCKS

  // 2. Event mapping & voice engine protocol errors must NEVER occur.
  val InvNoEventMappingErrors = not(mapSampleEventError)
  val InvNoVoiceEngineErrors = not(voiceEngineError)

  // 3. When transport is stopped or track is muted (before any new live pad press),
  //    specifically after Stop/Mute transitions, tracked audition table matches engine voices.
  val InvTrackedMatchesEngine =
    PITCHES.forall(p =>
      if (trackedAuditions.get(p).active)
        engineVoices.get(p) == Set(trackedAuditions.get(p).activationId)
      else
        engineVoices.get(p) == Set()
    )

  // 4. Phase accumulator stays strictly bounded in [0, SAMPLES_PER_MIN).
  val InvPhaseBounded = tickPhaseNum >= 0 and tickPhaseNum < SAMPLES_PER_MIN

  // Combined safety + bounded-liveness invariant for the fixed model
  val InvAllFixed =
    InvNoTempoStarvation and
    InvNoEventMappingErrors and
    InvNoVoiceEngineErrors and
    InvTrackedMatchesEngine and
    InvPhaseBounded
}
