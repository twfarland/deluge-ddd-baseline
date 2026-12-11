// SPDX-License-Identifier: GPL-3.0-or-later
#include "multiply.hpp"
#include <numeric>
#include <vector>

namespace deluge::core {

std::expected<std::optional<Condition>, MultiplyError> reduceIterationForCopy(
    Iteration iter, std::uint32_t factor, std::uint32_t copyIndex) {
    if (factor == 0 || copyIndex >= factor) {
        return std::unexpected(MultiplyError::InvalidFactor);
    }
    const std::uint32_t m = iter.denominator();
    const std::uint32_t target = static_cast<std::uint32_t>(iter.numerator() - 1U);
    if (factor == 1) {
        return std::optional<Condition>{iter};
    }
    const std::uint32_t g = std::gcd(factor, m);
    if (copyIndex % g != target % g) {
        return std::optional<Condition>{std::nullopt};
    }
    const std::uint32_t reducedM = m / g;
    if (reducedM == 1U) {
        return std::optional<Condition>{Always{}};
    }
    for (std::uint32_t r = 0; r < reducedM; ++r) {
        const std::uint64_t lhs =
            (static_cast<std::uint64_t>(factor) * r + copyIndex) % m;
        if (lhs == target) {
            auto reduced = Iteration::create(r + 1U, reducedM);
            if (!reduced) {
                return std::unexpected(MultiplyError::InvalidResult);
            }
            return std::optional<Condition>{*reduced};
        }
    }
    return std::unexpected(MultiplyError::InvalidResult);
}

std::expected<std::size_t, MultiplyError> requiredNewNoteIdsForMultiply(
    const Clip& clip, std::uint32_t factor) {
    if (factor == 0) {
        return std::unexpected(MultiplyError::InvalidFactor);
    }
    const std::uint64_t newLen =
        static_cast<std::uint64_t>(clip.loopLength().value()) * factor;
    if (newLen > UINT32_MAX) {
        return std::unexpected(MultiplyError::LengthOverflow);
    }
    if (factor == 1) {
        return static_cast<std::size_t>(0);
    }
    for (const auto& note : clip.notes()) {
        if (std::holds_alternative<SustainedLoop>(note.articulation()) &&
            !std::holds_alternative<Always>(note.condition())) {
            return std::unexpected(MultiplyError::UnsupportedConditionalSustain);
        }
    }
    std::size_t extra = 0;
    for (const auto& note : clip.notes()) {
        if (std::holds_alternative<SustainedLoop>(note.articulation())) {
            continue;
        }
        std::size_t emitted = 0;
        const auto noteCond = note.condition();
        if (const auto* iter = std::get_if<Iteration>(&noteCond)) {
            for (std::uint32_t j = 0; j < factor; ++j) {
                auto red = reduceIterationForCopy(*iter, factor, j);
                if (!red) return std::unexpected(red.error());
                if (red->has_value()) ++emitted;
            }
        } else {
            emitted = static_cast<std::size_t>(factor);
        }
        if (emitted > 1) {
            extra += (emitted - 1);
        }
    }
    return extra;
}

namespace {

std::expected<void, MultiplyError> appendMultipliedCopies(
    const Note& note,
    std::uint64_t oldLen,
    std::uint32_t factor,
    std::span<const NoteId> newNoteIds,
    std::size_t& idCursor,
    std::vector<Note>& outNotes) {
    if (std::holds_alternative<SustainedLoop>(note.articulation())) {
        // Always sustained loop extends to newLoop without extra copies.
        outNotes.push_back(note);
        return {};
    }
    bool keptOriginal = false;
    const auto origCond = note.condition();
    for (std::uint32_t j = 0; j < factor; ++j) {
        Condition cond = origCond;
        if (const auto* iter = std::get_if<Iteration>(&origCond)) {
            auto red = reduceIterationForCopy(*iter, factor, j);
            if (!red) return std::unexpected(red.error());
            if (!red->has_value()) continue;
            cond = **red;
        }
        NoteId id = note.id();
        if (!keptOriginal) {
            keptOriginal = true;
        } else {
            if (idCursor >= newNoteIds.size()) return std::unexpected(MultiplyError::InsufficientNoteIds);
            id = newNoteIds[idCursor++];
        }
        const std::uint64_t onset64 =
            static_cast<std::uint64_t>(note.onset().value()) + static_cast<std::uint64_t>(j) * oldLen;
        auto onset = TickPosition::create(onset64);
        if (!onset) return std::unexpected(MultiplyError::LengthOverflow);
        auto built = Note::create(id, *onset, note.pitch(), note.velocity(), note.articulation(), cond);
        if (!built) return std::unexpected(MultiplyError::InvalidResult);
        outNotes.push_back(*built);
    }
    return {};
}

} // namespace

std::expected<ClipMultiplicationChangeSet, MultiplyError> multiplyClip(
    const Clip& clip,
    const CrossScreenScope& scope,
    std::uint32_t factor,
    std::span<const NoteId> newNoteIds) {
    if (scope.clipId() != clip.id()) return std::unexpected(MultiplyError::WrongClip);
    if (factor == 0) return std::unexpected(MultiplyError::InvalidFactor);
    const std::uint64_t oldLen = clip.loopLength().value();
    const std::uint64_t newLen64 = oldLen * factor;
    if (newLen64 > UINT32_MAX) return std::unexpected(MultiplyError::LengthOverflow);
    auto newLoop = TickDuration::create(newLen64);
    if (!newLoop) return std::unexpected(MultiplyError::LengthOverflow);

    if (factor == 1) {
        auto normScope = scope.normalize(clip);
        if (!normScope) return std::unexpected(MultiplyError::WrongClip);
        return ClipMultiplicationChangeSet{clip, clip, scope, *normScope, 0};
    }

    // P009-S: reject atomically before any work if any authored sustain is conditional.
    for (const auto& note : clip.notes()) {
        if (std::holds_alternative<SustainedLoop>(note.articulation()) &&
            !std::holds_alternative<Always>(note.condition())) {
            return std::unexpected(MultiplyError::UnsupportedConditionalSustain);
        }
    }

    std::vector<Note> outNotes;
    std::size_t idCursor = 0;
    for (const auto& note : clip.notes()) {
        auto res = appendMultipliedCopies(note, oldLen, factor, newNoteIds, idCursor, outNotes);
        if (!res) return std::unexpected(res.error());
    }

    auto afterClip = Clip::create(clip.id(), *newLoop, outNotes);
    if (!afterClip) return std::unexpected(MultiplyError::InvalidResult);
    auto normScope = scope.normalize(*afterClip);
    if (!normScope) return std::unexpected(MultiplyError::InvalidResult);
    return ClipMultiplicationChangeSet{clip, *afterClip, scope, *normScope, idCursor};
}

std::expected<std::pair<Clip, CrossScreenScope>, MultiplyError>
ClipMultiplicationChangeSet::undo(
    const Clip& currentClip, const CrossScreenScope& currentScope) const {
    if (currentClip.id() != after.id() || currentScope.clipId() != after.id()) {
        return std::unexpected(MultiplyError::WrongClip);
    }
    if (currentClip != after) {
        return std::unexpected(MultiplyError::StaleClip);
    }
    if (currentScope != scopeAfter) {
        return std::unexpected(MultiplyError::StaleScope);
    }
    return std::pair<Clip, CrossScreenScope>{before, scopeBefore};
}

std::expected<std::pair<Clip, CrossScreenScope>, MultiplyError>
ClipMultiplicationChangeSet::redo(
    const Clip& currentClip, const CrossScreenScope& currentScope) const {
    if (currentClip.id() != before.id() || currentScope.clipId() != before.id()) {
        return std::unexpected(MultiplyError::WrongClip);
    }
    if (currentClip != before) {
        return std::unexpected(MultiplyError::StaleClip);
    }
    if (currentScope != scopeBefore) {
        return std::unexpected(MultiplyError::StaleScope);
    }
    return std::pair<Clip, CrossScreenScope>{after, scopeAfter};
}

} // namespace deluge::core
