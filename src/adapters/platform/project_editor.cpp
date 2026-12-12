// SPDX-License-Identifier: GPL-3.0-or-later
#include "project_editor.hpp"
#include <algorithm>

namespace deluge::adapters::platform {

LiveProjectEditor::LiveProjectEditor(core::Project initial)
    : project_(std::move(initial)) {
    std::uint32_t maxClip = 0u;
    std::uint32_t maxNote = 0u;
    for (const auto& tr : project_->tracks()) {
        for (const auto& cd : tr.clips()) {
            maxClip = std::max(maxClip, core::clipIdOf(cd).value());
            if (const auto* sc = std::get_if<core::SynthClip>(&cd)) {
                for (const auto& n : sc->clip.notes()) maxNote = std::max(maxNote, n.id().value());
            } else if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
                for (const auto& r : kc->rows()) {
                    for (const auto& n : r.notes()) maxNote = std::max(maxNote, n.id().value());
                }
            }
        }
    }
    nextClipId_ = maxClip + 1u;
    nextNoteId_ = maxNote + 1u;
}

void LiveProjectEditor::reset(core::Project fresh) {
    project_.emplace(std::move(fresh));
    undoStack_.clear();
    redoStack_.clear();
    std::uint32_t maxClip = 0u;
    std::uint32_t maxNote = 0u;
    for (const auto& tr : project_->tracks()) {
        for (const auto& cd : tr.clips()) {
            maxClip = std::max(maxClip, core::clipIdOf(cd).value());
            if (const auto* sc = std::get_if<core::SynthClip>(&cd)) {
                for (const auto& n : sc->clip.notes()) maxNote = std::max(maxNote, n.id().value());
            } else if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
                for (const auto& r : kc->rows()) {
                    for (const auto& n : r.notes()) maxNote = std::max(maxNote, n.id().value());
                }
            }
        }
    }
    nextClipId_ = maxClip + 1u;
    nextNoteId_ = maxNote + 1u;
}

std::uint32_t LiveProjectEditor::allocateNoteId() noexcept { return nextNoteId_++; }
std::uint32_t LiveProjectEditor::allocateClipId() noexcept { return nextClipId_++; }

void LiveProjectEditor::pushUndo(core::ProjectChange change) {
    if (undoStack_.size() >= kMaxUndoDepth) undoStack_.pop_front();
    undoStack_.push_back(std::move(change));
    redoStack_.clear();
}

std::expected<bool, LiveEditError> LiveProjectEditor::toggleClipStep(
    std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, std::uint8_t velocity) {
    if (trackIndex >= project_->tracks().size() || project_->tracks()[trackIndex].clips().empty()) {
        return std::unexpected(LiveEditError::InvalidTrack);
    }
    if (stepCol16 >= 16u) return std::unexpected(LiveEditError::InvalidStep);
    auto pitch = core::Pitch::create(std::clamp<std::int32_t>(midiPitch, 0, 127));
    auto vel = core::Velocity::create(std::clamp<std::uint8_t>(velocity, 1u, 127u));
    if (!pitch || !vel) return std::unexpected(LiveEditError::InvalidPitch);

    const auto& track = project_->tracks()[trackIndex];
    const auto& clipDef = track.clips()[0];
    const auto* sc = std::get_if<core::SynthClip>(&clipDef);
    if (!sc) return std::unexpected(LiveEditError::DomainRejected);

    const std::uint32_t loopLen = std::max<std::uint32_t>(1u, sc->clip.loopLength().value());
    const std::uint32_t stepTick = (static_cast<std::uint32_t>(stepCol16) * loopLen) / 16u;
    const std::uint32_t stepDur = std::max<std::uint32_t>(1u, loopLen / 16u);

    std::vector<core::Note> updated;
    updated.reserve(sc->clip.notes().size() + 1u);
    bool removed = false;
    for (const auto& n : sc->clip.notes()) {
        const std::uint8_t col = static_cast<std::uint8_t>((n.onset().value() * 16u) / loopLen) & 15u;
        if (!removed && col == stepCol16 && n.pitch() == *pitch) {
            removed = true;
            continue;
        }
        updated.push_back(n);
    }
    if (!removed) {
        auto nid = core::NoteId::create(allocateNoteId());
        auto onset = core::TickPosition::create(stepTick);
        auto dur = core::TickDuration::create(stepDur);
        if (!nid || !onset || !dur) return std::unexpected(LiveEditError::DomainRejected);
        auto note = core::Note::create(*nid, *onset, *pitch, *vel, core::FiniteGate{*dur}, core::Always{});
        if (!note) return std::unexpected(LiveEditError::DomainRejected);
        updated.push_back(*note);
    }

    auto newClip = core::Clip::create(sc->clip.id(), sc->clip.loopLength(), updated);
    if (!newClip) return std::unexpected(LiveEditError::DomainRejected);
    auto change = core::replaceProjectClip(*project_, track.id(), core::SynthClip{std::move(*newClip)});
    if (!change) return std::unexpected(LiveEditError::DomainRejected);
    project_.emplace(change->after);
    pushUndo(std::move(*change));
    return !removed;
}

std::expected<void, LiveEditError> LiveProjectEditor::editStepNoteParams(
    std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, const StepParamEdit& edit) {
    if (trackIndex >= project_->tracks().size() || project_->tracks()[trackIndex].clips().empty()) {
        return std::unexpected(LiveEditError::InvalidTrack);
    }
    if (stepCol16 >= 16u) return std::unexpected(LiveEditError::InvalidStep);
    auto pitch = core::Pitch::create(std::clamp<std::int32_t>(midiPitch, 0, 127));
    if (!pitch) return std::unexpected(LiveEditError::InvalidPitch);

    const auto& track = project_->tracks()[trackIndex];
    const auto* sc = std::get_if<core::SynthClip>(&track.clips()[0]);
    if (!sc) return std::unexpected(LiveEditError::DomainRejected);

    const std::uint32_t loopLen = std::max<std::uint32_t>(1u, sc->clip.loopLength().value());
    std::vector<core::Note> updated;
    updated.reserve(sc->clip.notes().size());
    bool found = false;
    for (const auto& n : sc->clip.notes()) {
        const std::uint8_t col = static_cast<std::uint8_t>((n.onset().value() * 16u) / loopLen) & 15u;
        if (!found && col == stepCol16 && n.pitch() == *pitch) {
            found = true;
            core::Velocity vel = n.velocity();
            if (edit.velocity) {
                auto v = core::Velocity::create(std::clamp<std::uint8_t>(*edit.velocity, 1u, 127u));
                if (!v) return std::unexpected(LiveEditError::DomainRejected);
                vel = *v;
            }
            core::Articulation art = n.articulation();
            if (edit.durationTicks) {
                auto dur = core::TickDuration::create(std::max<std::uint32_t>(1u, *edit.durationTicks));
                if (!dur) return std::unexpected(LiveEditError::DomainRejected);
                art = core::FiniteGate{*dur};
            }
            const core::Condition cond = edit.condition.value_or(n.condition());
            auto replaced = core::Note::create(n.id(), n.onset(), n.pitch(), vel, art, cond);
            if (!replaced) return std::unexpected(LiveEditError::DomainRejected);
            updated.push_back(*replaced);
        } else {
            updated.push_back(n);
        }
    }
    if (!found) return std::unexpected(LiveEditError::InvalidStep);

    auto newClip = core::Clip::create(sc->clip.id(), sc->clip.loopLength(), updated);
    if (!newClip) return std::unexpected(LiveEditError::DomainRejected);
    auto change = core::replaceProjectClip(*project_, track.id(), core::SynthClip{std::move(*newClip)});
    if (!change) return std::unexpected(LiveEditError::DomainRejected);
    project_.emplace(change->after);
    pushUndo(std::move(*change));
    return {};
}

std::expected<core::ClipId, LiveEditError> LiveProjectEditor::cloneFirstClip(std::size_t trackIndex) {
    if (trackIndex >= project_->tracks().size() || project_->tracks()[trackIndex].clips().empty()) {
        return std::unexpected(LiveEditError::InvalidTrack);
    }
    auto newCid = core::ClipId::create(allocateClipId());
    if (!newCid) return std::unexpected(LiveEditError::DomainRejected);

    std::vector<core::Track> newTracks;
    newTracks.reserve(project_->tracks().size());
    for (std::size_t ti = 0; ti < project_->tracks().size(); ++ti) {
        const auto& tr = project_->tracks()[ti];
        if (ti != trackIndex) { newTracks.push_back(tr); continue; }
        std::vector<core::ClipDefinition> clips(tr.clips().begin(), tr.clips().end());
        if (const auto* sc = std::get_if<core::SynthClip>(&clips[0])) {
            auto cloned = core::Clip::create(*newCid, sc->clip.loopLength(), sc->clip.notes());
            if (!cloned) return std::unexpected(LiveEditError::DomainRejected);
            clips.push_back(core::SynthClip{std::move(*cloned)});
        } else if (const auto* kc = std::get_if<core::KitClip>(&clips[0])) {
            auto cloned = core::KitClip::create(*newCid, kc->loopLength(), kc->rows());
            if (!cloned) return std::unexpected(LiveEditError::DomainRejected);
            clips.push_back(std::move(*cloned));
        }
        auto rebuilt = core::Track::create(tr.id(), tr.kind(), clips);
        if (!rebuilt) return std::unexpected(LiveEditError::DomainRejected);
        newTracks.push_back(std::move(*rebuilt));
    }

    auto after = core::Project::create(newTracks, project_->sections());
    if (!after) return std::unexpected(LiveEditError::DomainRejected);
    core::ProjectChange change{*project_, std::move(*after)};
    project_.emplace(change.after);
    pushUndo(std::move(change));
    return *newCid;
}

std::expected<void, LiveEditError> LiveProjectEditor::undo() {
    if (undoStack_.empty()) return std::unexpected(LiveEditError::NothingToUndo);
    auto ch = std::move(undoStack_.back());
    undoStack_.pop_back();
    auto prev = core::undoProjectChange(*project_, ch);
    if (!prev) return std::unexpected(LiveEditError::DomainRejected);
    project_.emplace(std::move(*prev));
    redoStack_.push_back(std::move(ch));
    return {};
}

std::expected<void, LiveEditError> LiveProjectEditor::redo() {
    if (redoStack_.empty()) return std::unexpected(LiveEditError::NothingToRedo);
    auto ch = std::move(redoStack_.back());
    redoStack_.pop_back();
    auto next = core::redoProjectChange(*project_, ch);
    if (!next) return std::unexpected(LiveEditError::DomainRejected);
    project_.emplace(std::move(*next));
    undoStack_.push_back(std::move(ch));
    return {};
}

std::uint16_t LiveProjectEditor::stepMask16(std::size_t trackIndex) const noexcept {
    if (trackIndex >= project_->tracks().size() || project_->tracks()[trackIndex].clips().empty()) return 0u;
    std::uint16_t mask = 0u;
    const auto& cd = project_->tracks()[trackIndex].clips()[0];
    if (const auto* sc = std::get_if<core::SynthClip>(&cd)) {
        const std::uint64_t len = std::max<std::uint64_t>(1u, sc->clip.loopLength().value());
        for (const auto& n : sc->clip.notes()) {
            mask |= static_cast<std::uint16_t>(1u << (static_cast<std::size_t>((n.onset().value() * 16u) / len) & 15u));
        }
    } else if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
        const std::uint64_t len = std::max<std::uint64_t>(1u, kc->loopLength().value());
        for (const auto& r : kc->rows()) {
            for (const auto& n : r.notes()) {
                mask |= static_cast<std::uint16_t>(1u << (static_cast<std::size_t>((n.onset().value() * 16u) / len) & 15u));
            }
        }
    }
    return mask;
}

} // namespace deluge::adapters::platform
