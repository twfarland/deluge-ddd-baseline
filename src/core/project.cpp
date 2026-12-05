// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.hpp"
#include <algorithm>

namespace deluge::core {
namespace {

bool trackEventLess(const TrackTimedEvent& a, const TrackTimedEvent& b) noexcept {
    if (a.event.tick != b.event.tick) return a.event.tick.value() < b.event.tick.value();
    if (a.event.kind != b.event.kind) return a.event.kind == EventKind::Off;
    if (a.track != b.track) return a.track.value() < b.track.value();
    if (a.clip != b.clip) return a.clip.value() < b.clip.value();
    const bool aHasRow = a.drumRow.has_value();
    const bool bHasRow = b.drumRow.has_value();
    if (aHasRow != bHasRow) return !aHasRow;
    if (aHasRow && a.drumRow != b.drumRow) return a.drumRow->value() < b.drumRow->value();
    if (a.event.pitch != b.event.pitch) return a.event.pitch.value() < b.event.pitch.value();
    return a.event.identity.note.value() < b.event.identity.note.value();
}

} // namespace

KitRow::KitRow(DrumRowId id, Pitch triggerPitch, TickDuration loopLength, std::vector<Note> notes)
    : id_(id), triggerPitch_(triggerPitch), loopLength_(loopLength), notes_(std::move(notes)) {}

std::expected<KitRow, ProjectError> KitRow::create(
    DrumRowId id, Pitch triggerPitch, TickDuration loopLength, std::span<const Note> notes) {
    for (const auto& n : notes) {
        if (n.pitch() != triggerPitch) return std::unexpected(ProjectError::PitchMismatch);
    }
    auto validated = Clip::create(*ClipId::create(1), loopLength, notes);
    if (!validated) {
        if (validated.error() == ValidationError::DuplicateNoteId) {
            return std::unexpected(ProjectError::DuplicateNoteId);
        }
        return std::unexpected(ProjectError::InvalidNoteData);
    }
    std::vector<Note> owned(validated->notes().begin(), validated->notes().end());
    return KitRow(id, triggerPitch, loopLength, std::move(owned));
}

KitClip::KitClip(ClipId id, TickDuration loopLength, std::vector<KitRow> rows)
    : id_(id), loopLength_(loopLength), rows_(std::move(rows)) {}

std::expected<KitClip, ProjectError> KitClip::create(
    ClipId id, TickDuration loopLength, std::span<const KitRow> rows) {
    std::vector<DrumRowId> seenRows;
    std::vector<NoteId> seenNotes;
    seenRows.reserve(rows.size());
    for (const auto& row : rows) {
        if (std::find(seenRows.begin(), seenRows.end(), row.id()) != seenRows.end()) {
            return std::unexpected(ProjectError::DuplicateDrumRowId);
        }
        seenRows.push_back(row.id());
        for (const auto& note : row.notes()) {
            if (std::find(seenNotes.begin(), seenNotes.end(), note.id()) != seenNotes.end()) {
                return std::unexpected(ProjectError::DuplicateNoteId);
            }
            seenNotes.push_back(note.id());
        }
    }
    std::vector<KitRow> owned(rows.begin(), rows.end());
    return KitClip(id, loopLength, std::move(owned));
}

ClipId clipIdOf(const ClipDefinition& def) noexcept {
    if (const auto* s = std::get_if<SynthClip>(&def)) return s->clip.id();
    return std::get<KitClip>(def).id();
}

TickDuration clipLoopLengthOf(const ClipDefinition& def) noexcept {
    if (const auto* s = std::get_if<SynthClip>(&def)) return s->clip.loopLength();
    return std::get<KitClip>(def).loopLength();
}

Track::Track(TrackId id, TrackKind kind, std::vector<ClipDefinition> clips)
    : id_(id), kind_(kind), clips_(std::move(clips)) {}

std::expected<Track, ProjectError> Track::create(
    TrackId id, TrackKind kind, std::span<const ClipDefinition> clips) {
    std::vector<ClipId> seenClips;
    seenClips.reserve(clips.size());
    for (const auto& c : clips) {
        const bool isSynth = std::holds_alternative<SynthClip>(c);
        if ((kind == TrackKind::Synth && !isSynth) || (kind == TrackKind::Kit && isSynth)) {
            return std::unexpected(ProjectError::TrackKindMismatch);
        }
        const auto cid = clipIdOf(c);
        if (std::find(seenClips.begin(), seenClips.end(), cid) != seenClips.end()) {
            return std::unexpected(ProjectError::DuplicateClipId);
        }
        seenClips.push_back(cid);
    }
    std::vector<ClipDefinition> owned(clips.begin(), clips.end());
    return Track(id, kind, std::move(owned));
}

Section::Section(SectionId id, std::uint16_t maxRepeats, std::vector<ClipId> clipIds)
    : id_(id), maxRepeats_(maxRepeats), clipIds_(std::move(clipIds)) {}

std::expected<Section, ProjectError> Section::create(
    SectionId id, std::uint16_t maxRepeats, std::span<const ClipId> clipIds) {
    std::vector<ClipId> seen;
    seen.reserve(clipIds.size());
    for (const auto cid : clipIds) {
        if (std::find(seen.begin(), seen.end(), cid) != seen.end()) {
            return std::unexpected(ProjectError::DuplicateClipId);
        }
        seen.push_back(cid);
    }
    return Section(id, maxRepeats, std::move(seen));
}

Project::Project(std::vector<Track> tracks, std::vector<Section> sections)
    : tracks_(std::move(tracks)), sections_(std::move(sections)) {}

std::expected<Project, ProjectError> Project::create(
    std::span<const Track> tracks, std::span<const Section> sections) {
    std::vector<TrackId> seenTracks;
    std::vector<std::pair<ClipId, TrackId>> clipToTrack;
    seenTracks.reserve(tracks.size());
    for (const auto& track : tracks) {
        if (std::find(seenTracks.begin(), seenTracks.end(), track.id()) != seenTracks.end()) {
            return std::unexpected(ProjectError::DuplicateTrackId);
        }
        seenTracks.push_back(track.id());
        for (const auto& clip : track.clips()) {
            const auto cid = clipIdOf(clip);
            for (const auto& entry : clipToTrack) {
                if (entry.first == cid) return std::unexpected(ProjectError::DuplicateClipId);
            }
            clipToTrack.emplace_back(cid, track.id());
        }
    }

    std::vector<SectionId> seenSections;
    seenSections.reserve(sections.size());
    for (const auto& sec : sections) {
        if (std::find(seenSections.begin(), seenSections.end(), sec.id()) != seenSections.end()) {
            return std::unexpected(ProjectError::DuplicateSectionId);
        }
        seenSections.push_back(sec.id());
        std::vector<TrackId> tracksInSection;
        for (const auto cid : sec.clipIds()) {
            auto it = std::find_if(clipToTrack.begin(), clipToTrack.end(),
                                   [&](const auto& e) { return e.first == cid; });
            if (it == clipToTrack.end()) return std::unexpected(ProjectError::UnknownClip);
            if (std::find(tracksInSection.begin(), tracksInSection.end(), it->second) != tracksInSection.end()) {
                return std::unexpected(ProjectError::MultipleClipsPerTrackInSection);
            }
            tracksInSection.push_back(it->second);
        }
    }

    std::vector<Track> ownedTracks(tracks.begin(), tracks.end());
    std::vector<Section> ownedSections(sections.begin(), sections.end());
    return Project(std::move(ownedTracks), std::move(ownedSections));
}

std::expected<ProjectChange, ProjectError> replaceProjectClip(
    const Project& project, TrackId trackId, const ClipDefinition& replacement) {
    const auto targetClipId = clipIdOf(replacement);
    std::vector<Track> newTracks;
    newTracks.reserve(project.tracks().size());
    bool foundTrack = false;
    bool foundClip = false;

    for (const auto& track : project.tracks()) {
        if (track.id() != trackId) {
            newTracks.push_back(track);
            continue;
        }
        foundTrack = true;
        std::vector<ClipDefinition> updatedClips;
        updatedClips.reserve(track.clips().size());
        for (const auto& clip : track.clips()) {
            if (clipIdOf(clip) == targetClipId) {
                foundClip = true;
                updatedClips.push_back(replacement);
            } else {
                updatedClips.push_back(clip);
            }
        }
        if (!foundClip) return std::unexpected(ProjectError::UnknownClip);
        auto rebuiltTrack = Track::create(track.id(), track.kind(), updatedClips);
        if (!rebuiltTrack) return std::unexpected(rebuiltTrack.error());
        newTracks.push_back(std::move(*rebuiltTrack));
    }
    if (!foundTrack) return std::unexpected(ProjectError::UnknownTrack);

    auto after = Project::create(newTracks, project.sections());
    if (!after) return std::unexpected(after.error());
    return ProjectChange{project, std::move(*after)};
}

std::expected<Project, ProjectError> undoProjectChange(
    const Project& current, const ProjectChange& change) {
    if (current != change.after) return std::unexpected(ProjectError::StaleProject);
    return change.before;
}

std::expected<Project, ProjectError> redoProjectChange(
    const Project& current, const ProjectChange& change) {
    if (current != change.before) return std::unexpected(ProjectError::StaleProject);
    return change.after;
}

RtProjectScheduler::RtProjectScheduler(std::vector<LaneSlot> lanes,
                                       std::vector<SectionBinding> sections,
                                       std::size_t maxEventsPerLane)
    : lanes_(std::move(lanes)),
      sections_(std::move(sections)),
      targetLaneMask_(lanes_.size(), 0) {
    laneBackups_.reserve(lanes_.size());
    for (const auto& lane : lanes_) {
        laneBackups_.push_back(LaneBackup{lane.player.makeSnapshotBuffer(), lane.active});
    }
    const TimedEvent dummy{*AbsoluteTick::create(0), EventKind::Off,
                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                           *Pitch::create(0), *Velocity::create(1)};
    laneEventScratch_.assign(maxEventsPerLane, dummy);
}

RtProjectScheduler::SchedulerRollback RtProjectScheduler::captureRollback() noexcept {
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        lanes_[i].player.captureInto(laneBackups_[i].playerState);
        laneBackups_[i].active = lanes_[i].active;
    }
    return SchedulerRollback{
        playbackMode_, playing_, cursor_, nextActivationId_,
        activeSection_, pendingSection_, pendingLaunchTick_};
}

void RtProjectScheduler::restoreRollback(const SchedulerRollback& rb) noexcept {
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        lanes_[i].player.restoreFrom(laneBackups_[i].playerState);
        lanes_[i].active = laneBackups_[i].active;
    }
    playbackMode_ = rb.playbackMode;
    playing_ = rb.playing;
    cursor_ = rb.cursor;
    nextActivationId_ = rb.nextActivationId;
    activeSection_ = rb.activeSection;
    pendingSection_ = rb.pendingSection;
    pendingLaunchTick_ = rb.pendingLaunchTick;
}

std::expected<RtProjectScheduler, ProjectError> RtProjectScheduler::create(
    const Project& project,
    std::size_t maxSoundingPerLane,
    std::size_t maxEventsPerLane) {
    std::vector<LaneSlot> lanes;
    const auto initialAct = *ActivationId::create(1);
    const auto zeroTick = *AbsoluteTick::create(0);

    for (const auto& track : project.tracks()) {
        for (const auto& clipDef : track.clips()) {
            if (const auto* synth = std::get_if<SynthClip>(&clipDef)) {
                auto player = rt::RtClipPlayer::create(synth->clip, initialAct, zeroTick, maxSoundingPerLane);
                if (!player) return std::unexpected(ProjectError::PlaybackFailure);
                // Deactivate initially; startFromStopped activates selected section.
                std::span<TimedEvent> emptyBuf;
                (void)player->stopInto(zeroTick, emptyBuf);
                lanes.push_back(LaneSlot{track.id(), synth->clip.id(), std::nullopt, std::move(*player), false});
            } else {
                const auto& kit = std::get<KitClip>(clipDef);
                for (const auto& row : kit.rows()) {
                    auto rowClip = Clip::create(kit.id(), row.loopLength(), row.notes());
                    if (!rowClip) return std::unexpected(ProjectError::InvalidNoteData);
                    auto player = rt::RtClipPlayer::create(*rowClip, initialAct, zeroTick, maxSoundingPerLane);
                    if (!player) return std::unexpected(ProjectError::PlaybackFailure);
                    std::span<TimedEvent> emptyBuf;
                    (void)player->stopInto(zeroTick, emptyBuf);
                    lanes.push_back(LaneSlot{track.id(), kit.id(), row.id(), std::move(*player), false});
                }
            }
        }
    }

    std::vector<SectionBinding> bindings;
    bindings.reserve(project.sections().size());
    for (const auto& sec : project.sections()) {
        SectionBinding binding{sec.id(), sec.maxRepeats(), {}};
        for (const auto cid : sec.clipIds()) {
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                if (lanes[i].clip == cid) binding.laneIndices.push_back(i);
            }
        }
        bindings.push_back(std::move(binding));
    }

    return RtProjectScheduler(std::move(lanes), std::move(bindings), maxEventsPerLane);
}

const RtProjectScheduler::SectionBinding* RtProjectScheduler::findSection(SectionId id) const noexcept {
    for (const auto& s : sections_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

std::expected<void, ProjectError> RtProjectScheduler::startFromStopped(
    AbsoluteTick at, std::optional<SectionId> sessionSection) {
    if (playing_) return std::unexpected(ProjectError::InvalidLaunchTick);

    if (viewMode_ == ViewMode::ArrangerView) {
        cursor_ = at;
        pendingSection_.reset();
        pendingLaunchTick_.reset();
        playbackMode_ = PlaybackMode::Arranger;
        activeSection_.reset();
        playing_ = true;
        return {};
    }

    const SectionBinding* binding = nullptr;
    if (sessionSection) {
        binding = findSection(*sessionSection);
        if (!binding) return std::unexpected(ProjectError::UnknownSection);
    }

    const auto rb = captureRollback();
    cursor_ = at;
    pendingSection_.reset();
    pendingLaunchTick_.reset();
    playbackMode_ = PlaybackMode::Session;
    if (binding) {
        for (auto& lane : lanes_) lane.active = false;
        for (const auto idx : binding->laneIndices) {
            auto actId = ActivationId::create(nextActivationId_++);
            if (!actId) {
                restoreRollback(rb);
                return std::unexpected(ProjectError::PlaybackFailure);
            }
            auto ok = lanes_[idx].player.activateInPlace(*actId, at);
            if (!ok) {
                restoreRollback(rb);
                return std::unexpected(ProjectError::PlaybackFailure);
            }
            lanes_[idx].active = true;
        }
        activeSection_ = *sessionSection;
    } else {
        activeSection_.reset();
    }
    playing_ = true;
    return {};
}

std::expected<void, ProjectError> RtProjectScheduler::requestSectionLaunch(
    SectionId target, AbsoluteTick launchTick) {
    if (!findSection(target)) return std::unexpected(ProjectError::UnknownSection);
    if (launchTick.value() < cursor_.value()) return std::unexpected(ProjectError::InvalidLaunchTick);
    pendingSection_ = target;
    pendingLaunchTick_ = launchTick;
    return {};
}

std::expected<std::size_t, ProjectError> RtProjectScheduler::switchToSection(
    const SectionBinding& target, AbsoluteTick at, std::span<TrackTimedEvent> outBuffer) {
    std::fill(targetLaneMask_.begin(), targetLaneMask_.end(), 0);
    for (const auto idx : target.laneIndices) targetLaneMask_[idx] = 1;

    // Pre-check total releases fit in outBuffer and per-lane scratch before mutating any lane.
    std::size_t totalReleases = 0;
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        if (lanes_[i].active && !targetLaneMask_[i]) {
            const auto laneSounding = lanes_[i].player.sounding().size();
            if (laneSounding > laneEventScratch_.size()) {
                return std::unexpected(ProjectError::EventLimit);
            }
            totalReleases += laneSounding;
        }
    }
    if (totalReleases > outBuffer.size()) return std::unexpected(ProjectError::EventLimit);

    std::size_t written = 0;
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        if (lanes_[i].active && !targetLaneMask_[i]) {
            auto count = lanes_[i].player.stopInto(at, laneEventScratch_);
            if (!count) return std::unexpected(ProjectError::PlaybackFailure);
            for (std::size_t k = 0; k < *count; ++k) {
                outBuffer[written++] = TrackTimedEvent{
                    lanes_[i].track, lanes_[i].clip, lanes_[i].drumRow, laneEventScratch_[k]};
            }
            lanes_[i].active = false;
        }
    }
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
        if (!lanes_[i].active && targetLaneMask_[i]) {
            auto actId = ActivationId::create(nextActivationId_++);
            if (!actId) return std::unexpected(ProjectError::PlaybackFailure);
            auto ok = lanes_[i].player.activateInPlace(*actId, at);
            if (!ok) return std::unexpected(ProjectError::PlaybackFailure);
            lanes_[i].active = true;
        }
    }

    // Explicit section launch overrides playbackMode to Session (P013).
    playbackMode_ = PlaybackMode::Session;
    activeSection_ = target.id;
    pendingSection_.reset();
    pendingLaunchTick_.reset();
    return written;
}

std::expected<std::pair<std::size_t, std::size_t>, ProjectError> RtProjectScheduler::scheduleActiveWindow(
    AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets,
    std::span<TrackTimedEvent> outBuffer, SchedulingLimits perLaneLimits) {
    std::size_t written = 0;
    std::size_t consumed = 0;

    for (auto& lane : lanes_) {
        if (!lane.active) continue;
        auto res = lane.player.scheduleInto(
            begin, end, tickets.subspan(consumed), laneEventScratch_, perLaneLimits);
        if (!res) return std::unexpected(ProjectError::PlaybackFailure);
        if (written + res->eventCount > outBuffer.size()) {
            return std::unexpected(ProjectError::EventLimit);
        }
        for (std::size_t k = 0; k < res->eventCount; ++k) {
            outBuffer[written++] = TrackTimedEvent{lane.track, lane.clip, lane.drumRow, laneEventScratch_[k]};
        }
        consumed += res->ticketsConsumed;
    }

    return std::pair{written, consumed};
}

std::expected<MultiTrackStepResult, ProjectError> RtProjectScheduler::stepInto(
    AbsoluteTick begin,
    AbsoluteTick end,
    std::span<const int> tickets,
    std::span<TrackTimedEvent> outputBuffer,
    SchedulingLimits perLaneLimits) {
    if (!playing_) return std::unexpected(ProjectError::NotPlaying);
    if (begin != cursor_ || end.value() < begin.value()) {
        return std::unexpected(ProjectError::InvalidLaunchTick);
    }

    std::size_t totalWritten = 0;
    std::size_t totalConsumed = 0;
    bool switched = false;

    const bool hasLaunchInWindow =
        pendingSection_.has_value() && pendingLaunchTick_.has_value() &&
        pendingLaunchTick_->value() >= begin.value() &&
        pendingLaunchTick_->value() < end.value();

    if (hasLaunchInWindow) {
        const auto launchTick = *pendingLaunchTick_;
        const auto* targetBinding = findSection(*pendingSection_);
        if (!targetBinding) return std::unexpected(ProjectError::UnknownSection);

        const auto rb = captureRollback();

        if (launchTick.value() > begin.value()) {
            auto pre = scheduleActiveWindow(begin, launchTick, tickets, outputBuffer, perLaneLimits);
            if (!pre) {
                restoreRollback(rb);
                return std::unexpected(pre.error());
            }
            totalWritten += pre->first;
            totalConsumed += pre->second;
        }

        auto rel = switchToSection(*targetBinding, launchTick, outputBuffer.subspan(totalWritten));
        if (!rel) {
            restoreRollback(rb);
            return std::unexpected(rel.error());
        }
        totalWritten += *rel;
        switched = true;

        auto post = scheduleActiveWindow(
            launchTick, end, tickets.subspan(totalConsumed),
            outputBuffer.subspan(totalWritten), perLaneLimits);
        if (!post) {
            restoreRollback(rb);
            return std::unexpected(post.error());
        }
        totalWritten += post->first;
        totalConsumed += post->second;
    } else if (begin != end) {
        const auto rb = captureRollback();
        auto res = scheduleActiveWindow(begin, end, tickets, outputBuffer, perLaneLimits);
        if (!res) {
            restoreRollback(rb);
            return std::unexpected(res.error());
        }
        totalWritten += res->first;
        totalConsumed += res->second;
    }

    std::sort(outputBuffer.begin(), outputBuffer.begin() + static_cast<std::ptrdiff_t>(totalWritten), trackEventLess);
    cursor_ = end;
    return MultiTrackStepResult{totalWritten, totalConsumed, switched};
}

} // namespace deluge::core
