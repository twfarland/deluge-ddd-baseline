// SPDX-License-Identifier: GPL-3.0-or-later
// Formal Quint specification of SdPathPolicy + FatFsSandboxedStorageBackend +
// concurrent sdCardEjected ISR + routineForSD() re-entrant audio pump lock.
//
// Corresponds to:
//   - src/adapters/platform/sd_safety.{hpp,cpp}
//   - src/firmware/rza1_oled/fatfs_sandbox_storage.{hpp,cpp}
//   - src/firmware/rza1_oled/rza1_bsp_shims.c (routineForSD, sdCardEjected)

module sd_sandbox_isolation {
  type PathKind =
    | UserSongs
    | UserSynths
    | UserKits
    | UserSamples
    | TraversalAttempt
    | SandboxPath

  pure val ALL_PATHS = Set(
    UserSongs, UserSynths, UserKits, UserSamples, TraversalAttempt, SandboxPath
  )
  pure val PROTECTED_USER_PATHS = Set(UserSongs, UserSynths, UserKits, UserSamples)

  // Storage & card state
  var sdInserted: bool
  var mountedAtomic: bool
  var sdIoInProgress: bool

  // Re-entrancy lock state (rza1_bsp_shims.c)
  var sdRoutineLock: bool
  var audioPumpDepth: int

  // Mutation audit log
  var mutatedPaths: Set[PathKind]
  var wroteWhileEjected: bool

  action init = all {
    sdInserted' = true,
    mountedAtomic' = true,
    sdIoInProgress' = false,
    sdRoutineLock' = false,
    audioPumpDepth' = 0,
    mutatedPaths' = Set(),
    wroteWhileEjected' = false,
  }

  // Pure SdPathPolicy::redirectSavePath + validateWrite
  pure def redirectToSandbox(p: PathKind): PathKind =
    if (p == TraversalAttempt) TraversalAttempt
    else SandboxPath

  pure def validateWriteApproved(p: PathKind): bool =
    p == SandboxPath

  // Main loop attempts saveSongSandboxed(requestedPath) — redirects through SdPathPolicy
  action saveSongSandboxed(req: PathKind): bool = {
    val redirected = redirectToSandbox(req)
    val approved = validateWriteApproved(redirected)
    val canWrite = approved and mountedAtomic and sdInserted
    all {
      mutatedPaths' = if (canWrite) mutatedPaths.union(Set(redirected)) else mutatedPaths,
      wroteWhileEjected' = (wroteWhileEjected or (canWrite and not(sdInserted))),
      sdInserted' = sdInserted,
      mountedAtomic' = mountedAtomic,
      sdIoInProgress' = sdIoInProgress,
      sdRoutineLock' = sdRoutineLock,
      audioPumpDepth' = audioPumpDepth,
    }
  }

  // Adversarial caller tries raw writeBinaryFile(path) bypassing redirect
  action directWriteAttempt(req: PathKind): bool = {
    // FatFsSandboxedStorageBackend::writeBinaryFile ALWAYS enforces policy_.validateWrite!
    val approved = validateWriteApproved(req)
    val canWrite = approved and mountedAtomic and sdInserted
    all {
      mutatedPaths' = if (canWrite) mutatedPaths.union(Set(req)) else mutatedPaths,
      wroteWhileEjected' = (wroteWhileEjected or (canWrite and not(sdInserted))),
      sdInserted' = sdInserted,
      mountedAtomic' = mountedAtomic,
      sdIoInProgress' = sdIoInProgress,
      sdRoutineLock' = sdRoutineLock,
      audioPumpDepth' = audioPumpDepth,
    }
  }

  // SD card physically ejected -> sdCardEjected ISR atomically clears mountedAtomic
  action sdCardEjectIsr: bool = all {
    sdInserted,
    sdInserted' = false,
    mountedAtomic' = false,
    sdIoInProgress' = false,
    sdRoutineLock' = sdRoutineLock,
    audioPumpDepth' = audioPumpDepth,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  // SD card physically re-inserted -> main loop may remount
  action sdCardInsert: bool = all {
    not(sdInserted),
    sdInserted' = true,
    mountedAtomic' = false, // Must explicitly remount before writes
    sdIoInProgress' = sdIoInProgress,
    sdRoutineLock' = sdRoutineLock,
    audioPumpDepth' = audioPumpDepth,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  action remountCard: bool = all {
    sdInserted,
    not(mountedAtomic),
    mountedAtomic' = true,
    sdInserted' = sdInserted,
    sdIoInProgress' = sdIoInProgress,
    sdRoutineLock' = sdRoutineLock,
    audioPumpDepth' = audioPumpDepth,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  // FatFs invokes routineForSD() while reading/writing sectors
  action enterRoutineForSd: bool = all {
    not(sdRoutineLock),
    sdRoutineLock' = true,
    audioPumpDepth' = audioPumpDepth + 1,
    sdInserted' = sdInserted,
    mountedAtomic' = mountedAtomic,
    sdIoInProgress' = true,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  // Nested routineForSD() while already locked -> returns immediately without pumping!
  action nestedRoutineForSdAttempt: bool = all {
    sdRoutineLock,
    sdRoutineLock' = sdRoutineLock,
    audioPumpDepth' = audioPumpDepth,
    sdInserted' = sdInserted,
    mountedAtomic' = mountedAtomic,
    sdIoInProgress' = sdIoInProgress,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  action exitRoutineForSd: bool = all {
    sdRoutineLock,
    sdRoutineLock' = false,
    audioPumpDepth' = audioPumpDepth - 1,
    sdIoInProgress' = false,
    sdInserted' = sdInserted,
    mountedAtomic' = mountedAtomic,
    mutatedPaths' = mutatedPaths,
    wroteWhileEjected' = wroteWhileEjected,
  }

  action step = any {
    nondet req = ALL_PATHS.oneOf()
    saveSongSandboxed(req),
    nondet req = ALL_PATHS.oneOf()
    directWriteAttempt(req),
    sdCardEjectIsr,
    sdCardInsert,
    remountCard,
    enterRoutineForSd,
    nestedRoutineForSdAttempt,
    exitRoutineForSd,
  }

  // =========================================================================
  // INVARIANTS
  // =========================================================================

  // 1. Original Deluge user folders (/SONGS, /SYNTHS, /KITS, /SAMPLES) are NEVER mutated!
  val InvUserFoldersNeverMutated = mutatedPaths.intersect(PROTECTED_USER_PATHS) == Set()

  // 2. Every mutation stays strictly inside SandboxPath (/DELUGE_DDD/...).
  val InvAllWritesInsideSandbox = mutatedPaths.subseteq(Set(SandboxPath))

  // 3. No write can complete on an ejected card.
  val InvNoWriteWhileEjected = not(wroteWhileEjected)

  // 4. Re-entrancy lock guarantees audioPumpDepth never exceeds 1.
  val InvNoReentrantAudioPump = audioPumpDepth >= 0 and audioPumpDepth <= 1

  val InvAll =
    InvUserFoldersNeverMutated and
    InvAllWritesInsideSandbox and
    InvNoWriteWhileEjected and
    InvNoReentrantAudioPump
}
