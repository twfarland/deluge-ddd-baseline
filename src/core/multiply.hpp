// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "editing.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace deluge::core {

enum class MultiplyError {
    InvalidFactor,
    LengthOverflow,
    UnsupportedConditionalSustain,
    InsufficientNoteIds,
    WrongClip,
    StaleClip,
    StaleScope,
    InvalidResult
};

struct ClipMultiplicationChangeSet final {
    Clip before;
    Clip after;
    CrossScreenScope scopeBefore;
    CrossScreenScope scopeAfter;
    std::size_t noteIdsConsumed{0};

    std::expected<std::pair<Clip, CrossScreenScope>, MultiplyError> undo(
        const Clip& currentClip, const CrossScreenScope& currentScope) const;
    std::expected<std::pair<Clip, CrossScreenScope>, MultiplyError> redo(
        const Clip& currentClip, const CrossScreenScope& currentScope) const;

    bool operator==(const ClipMultiplicationChangeSet&) const = default;
};

// Reduces a finite note's Iteration(N, M) for copy index `copyIndex` in [0, factor)
// under forward integer multiplication by `factor >= 1`.
// Returns std::nullopt if this copy never fires under (factor * r + copyIndex) % M == N - 1,
// Always{} if M / gcd(factor, M) == 1, or the reduced Iteration(N', M').
std::expected<std::optional<Condition>, MultiplyError> reduceIterationForCopy(
    Iteration iter, std::uint32_t factor, std::uint32_t copyIndex);

// Computes the exact number of additional NoteIds required by `multiplyClip`
// (each note's first emitted copy keeps its original NoteId; subsequent copies
// consume IDs from `newNoteIds` in authored-note then ascending-copy order).
std::expected<std::size_t, MultiplyError> requiredNewNoteIdsForMultiply(
    const Clip& clip, std::uint32_t factor);

// P009 / P009-S forward integer clip length multiplication:
// - factor == 0 rejects with InvalidFactor.
// - factor == 1 is identity for every condition (including conditional sustains).
// - factor > 1:
//   * Rejects atomically with UnsupportedConditionalSustain if any authored
//     SustainedLoop note has a non-Always condition.
//   * Extends Always SustainedLoop notes to the new loop length without extra copies.
//   * Replicates FiniteGate notes across copies j in [0, factor), applying exact
//     congruence reduction for Iteration(N, M) and preserving Always / FreshPercent /
//     LatchedPercent conditions.
//   * Normalizes the clip's CrossScreenScope against the multiplied clip (P006).
std::expected<ClipMultiplicationChangeSet, MultiplyError> multiplyClip(
    const Clip& clip,
    const CrossScreenScope& scope,
    std::uint32_t factor,
    std::span<const NoteId> newNoteIds);

} // namespace deluge::core
