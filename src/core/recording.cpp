// SPDX-License-Identifier: GPL-3.0-or-later
#include "recording.hpp"

namespace deluge::core {

LiveRecorder LiveRecorder::create(
    ClipId clipId,
    TickDuration loopLength,
    AbsoluteTick loopOrigin,
    std::optional<TickDuration> quantizeGrid,
    RecordingLimits limits) {
    return LiveRecorder(clipId, loopLength, loopOrigin, quantizeGrid, limits);
}

RecordedNoteSpec LiveRecorder::finalizeNote(const HeldNote& h, AbsoluteTick offAt) const {
    const std::uint64_t loopLen = loopLength_.value();
    const std::uint64_t relOnset = (h.onsetTick.value() - loopOrigin_.value()) % loopLen;
    std::uint64_t snappedOnset = relOnset;
    if (quantizeGrid_.has_value()) {
        const std::uint64_t grid = quantizeGrid_->value();
        const std::uint64_t rounded = ((relOnset + grid / 2U) / grid) * grid;
        snappedOnset = rounded % loopLen;
    }
    const std::uint64_t rawDur = offAt.value() - h.onsetTick.value();
    const std::uint64_t clampedDur = rawDur == 0 ? 1U : (rawDur > loopLen ? loopLen : rawDur);
    return RecordedNoteSpec{
        h.pitch,
        *TickPosition::create(snappedOnset),
        h.velocity,
        *TickDuration::create(clampedDur)
    };
}

std::expected<void, RecordingError> LiveRecorder::recordNoteOn(
    Pitch pitch, Velocity velocity, AbsoluteTick at) {
    if (at.value() < loopOrigin_.value()) {
        return std::unexpected(RecordingError::InvalidTimestamp);
    }
    for (const auto& h : held_) {
        if (h.pitch == pitch) {
            return std::unexpected(RecordingError::DuplicateHeldPitch);
        }
    }
    if (held_.size() >= limits_.maxPending) {
        return std::unexpected(RecordingError::PendingLimit);
    }
    held_.push_back(HeldNote{pitch, velocity, at});
    return {};
}

std::expected<void, RecordingError> LiveRecorder::recordNoteOff(
    Pitch pitch, AbsoluteTick at) {
    std::size_t idx = held_.size();
    for (std::size_t i = 0; i < held_.size(); ++i) {
        if (held_[i].pitch == pitch) {
            idx = i;
            break;
        }
    }
    if (idx >= held_.size()) {
        return std::unexpected(RecordingError::UnknownHeldPitch);
    }
    if (at.value() < held_[idx].onsetTick.value()) {
        return std::unexpected(RecordingError::InvalidTimestamp);
    }
    if (completed_.size() >= limits_.maxCompleted) {
        return std::unexpected(RecordingError::CompletedLimit);
    }
    const HeldNote h = held_[idx];
    completed_.push_back(finalizeNote(h, at));
    held_.erase(held_.begin() + static_cast<std::ptrdiff_t>(idx));
    return {};
}

std::expected<std::size_t, RecordingError> LiveRecorder::flushHeldNotes(AbsoluteTick at) {
    if (held_.empty()) return static_cast<std::size_t>(0);
    if (completed_.size() + held_.size() > limits_.maxCompleted) {
        return std::unexpected(RecordingError::CompletedLimit);
    }
    for (const auto& h : held_) {
        if (at.value() < h.onsetTick.value()) {
            return std::unexpected(RecordingError::InvalidTimestamp);
        }
    }
    const std::size_t flushed = held_.size();
    for (const auto& h : held_) {
        completed_.push_back(finalizeNote(h, at));
    }
    held_.clear();
    return flushed;
}

std::expected<NoteChangeSet, RecordingError> LiveRecorder::commitToClip(
    const Clip& target, std::span<const NoteId> newNoteIds) const {
    if (target.id() != clipId_) {
        return std::unexpected(RecordingError::WrongClip);
    }
    if (target.loopLength() != loopLength_) {
        return std::unexpected(RecordingError::LoopLengthMismatch);
    }
    if (newNoteIds.size() < completed_.size()) {
        return std::unexpected(RecordingError::InsufficientNoteIds);
    }
    std::vector<NoteEdit> edits;
    edits.reserve(completed_.size());
    for (std::size_t i = 0; i < completed_.size(); ++i) {
        const auto& spec = completed_[i];
        auto note = Note::create(
            newNoteIds[i], spec.onset, spec.pitch, spec.velocity,
            FiniteGate{spec.duration}, Always{});
        if (!note) {
            return std::unexpected(RecordingError::CommitRejected);
        }
        edits.push_back(EnterNote{*note});
    }
    auto cs = editNotes(target, target.id(), edits);
    if (!cs) {
        return std::unexpected(RecordingError::CommitRejected);
    }
    return *cs;
}

} // namespace deluge::core
