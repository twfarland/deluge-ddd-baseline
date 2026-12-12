// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "project.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <vector>

namespace deluge::adapters::platform {

enum class LiveEditError {
    InvalidTrack,
    InvalidStep,
    InvalidPitch,
    NothingToUndo,
    NothingToRedo,
    DomainRejected
};

struct StepParamEdit final {
    std::optional<std::uint8_t> velocity{};
    std::optional<std::uint32_t> durationTicks{};
    std::optional<core::Condition> condition{};
};

// Bounded reversible editor for mutable Official 4.1.4 Project state (non-RT main loop).
// Uses domain core::editClipInProject / undoProjectChange / redoProjectChange exclusively
// so every Clip/Track/Section invariant remains unbreakable.
class LiveProjectEditor final {
public:
    static constexpr std::size_t kMaxUndoDepth = 32;

    explicit LiveProjectEditor(core::Project initial);

    [[nodiscard]] const core::Project& project() const noexcept { return *project_; }
    [[nodiscard]] std::size_t undoDepth() const noexcept { return undoStack_.size(); }
    [[nodiscard]] std::size_t redoDepth() const noexcept { return redoStack_.size(); }

    // Toggles a step note at quantized column [0..15] and pitch on the first clip of `trackIndex`.
    // Returns true if a note was added, false if an existing note at that column/pitch was removed.
    std::expected<bool, LiveEditError> toggleClipStep(
        std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, std::uint8_t velocity = 100u);

    // Edits velocity, gate length, and/or Official 4.x probability/iteration condition on an existing step note.
    std::expected<void, LiveEditError> editStepNoteParams(
        std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, const StepParamEdit& edit);

    // Clones the first clip of `trackIndex` into a new ClipId on the same track (Official Ch 7).
    std::expected<core::ClipId, LiveEditError> cloneFirstClip(std::size_t trackIndex);

    std::expected<void, LiveEditError> undo();
    std::expected<void, LiveEditError> redo();
    void reset(core::Project fresh);

    // Computes 16-column step LED bitmask for the active clip of `trackIndex`.
    [[nodiscard]] std::uint16_t stepMask16(std::size_t trackIndex) const noexcept;

private:
    std::uint32_t allocateNoteId() noexcept;
    std::uint32_t allocateClipId() noexcept;
    void pushUndo(core::ProjectChange change);

    std::optional<core::Project> project_;
    std::deque<core::ProjectChange> undoStack_;
    std::deque<core::ProjectChange> redoStack_;
    std::uint32_t nextNoteId_{10000u};
    std::uint32_t nextClipId_{1000u};
};

} // namespace deluge::adapters::platform
