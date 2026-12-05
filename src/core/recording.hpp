// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "editing.hpp"
#include "performance.hpp"
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace deluge::core {

enum class RecordingError {
    PendingLimit,
    CompletedLimit,
    DuplicateHeldPitch,
    UnknownHeldPitch,
    InvalidTimestamp,
    WrongClip,
    LoopLengthMismatch,
    InsufficientNoteIds,
    CommitRejected
};

struct RecordedNoteSpec final {
    Pitch pitch;
    TickPosition onset;
    Velocity velocity;
    TickDuration duration;
    bool operator==(const RecordedNoteSpec&) const = default;
};

struct RecordingLimits final {
    std::size_t maxPending;
    std::size_t maxCompleted;
};

// Pure bounded live-recording / overdub session accumulator.
// Captures timed NoteOn/NoteOff gestures against an explicit clip loop origin,
// applies optional onset quantization modulo loopLength, clamps finite durations
// to [1, loopLength], and commits all completed notes into a single reversible
// NoteChangeSet via `editNotes` (one atomic undo).
class LiveRecorder final {
public:
    static LiveRecorder create(
        ClipId clipId,
        TickDuration loopLength,
        AbsoluteTick loopOrigin,
        std::optional<TickDuration> quantizeGrid,
        RecordingLimits limits);

    std::expected<void, RecordingError> recordNoteOn(
        Pitch pitch, Velocity velocity, AbsoluteTick at);

    std::expected<void, RecordingError> recordNoteOff(
        Pitch pitch, AbsoluteTick at);

    // Closes all currently held notes at `at` (e.g., on transport stop).
    // Atomic: if any held note has onset > at or completed capacity would overflow,
    // no held note is modified.
    std::expected<std::size_t, RecordingError> flushHeldNotes(AbsoluteTick at);

    // Commits all completed notes into `target` as a single reversible NoteChangeSet.
    // Leaves `target` untouched on any error.
    std::expected<NoteChangeSet, RecordingError> commitToClip(
        const Clip& target, std::span<const NoteId> newNoteIds) const;

    ClipId clipId() const noexcept { return clipId_; }
    TickDuration loopLength() const noexcept { return loopLength_; }
    AbsoluteTick loopOrigin() const noexcept { return loopOrigin_; }
    std::optional<TickDuration> quantizeGrid() const noexcept { return quantizeGrid_; }
    std::size_t heldCount() const noexcept { return held_.size(); }
    std::span<const RecordedNoteSpec> completed() const & noexcept { return completed_; }
    std::span<const RecordedNoteSpec> completed() const && = delete;

private:
    struct HeldNote final {
        Pitch pitch;
        Velocity velocity;
        AbsoluteTick onsetTick;
    };

    LiveRecorder(ClipId clipId, TickDuration loopLength, AbsoluteTick loopOrigin,
                 std::optional<TickDuration> quantizeGrid, RecordingLimits limits)
        : clipId_(clipId), loopLength_(loopLength), loopOrigin_(loopOrigin),
          quantizeGrid_(quantizeGrid), limits_(limits) {}

    RecordedNoteSpec finalizeNote(const HeldNote& h, AbsoluteTick offAt) const;

    ClipId clipId_;
    TickDuration loopLength_;
    AbsoluteTick loopOrigin_;
    std::optional<TickDuration> quantizeGrid_;
    RecordingLimits limits_;
    std::vector<HeldNote> held_;
    std::vector<RecordedNoteSpec> completed_;
};

} // namespace deluge::core
