// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.hpp"
#include <algorithm>

namespace deluge::core {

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
        const bool expectsKit = (kind == TrackKind::Kit);
        if ((expectsKit && isSynth) || (!expectsKit && !isSynth)) {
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

} // namespace deluge::core
