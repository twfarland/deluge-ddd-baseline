// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.hpp"
#include "CppUTest/TestHarness.h"
#include <vector>

using namespace deluge::core;

namespace {
Project makeSampleProject() {
    // Track 1: Synth with 2 clips (Clip 10 for Section 0, Clip 11 for Section 1)
    std::vector<Note> synthNotesA = {
        *Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                      *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{}),
        *Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(48),
                      *Velocity::create(70), SustainedLoop{}, Always{}),
    };
    auto synthClipA = SynthClip{*Clip::create(*ClipId::create(10), *TickDuration::create(8), synthNotesA)};

    std::vector<Note> synthNotesB = {
        *Note::create(*NoteId::create(3), *TickPosition::create(0), *Pitch::create(67),
                      *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{}),
    };
    auto synthClipB = SynthClip{*Clip::create(*ClipId::create(11), *TickDuration::create(8), synthNotesB)};

    std::vector<ClipDefinition> synthClips = {synthClipA, synthClipB};
    auto synthTrack = *Track::create(*TrackId::create(1), TrackKind::Synth, synthClips);

    // Track 2: Kit with 1 clip (Clip 20) containing 2 independent-loop rows:
    // Row 1 (Kick, pitch 36): loopLength 8, onset 0, Always
    // Row 2 (Hat, pitch 42):  loopLength 6, onset 0, Iteration 2-of-2 (fires at ticks 6, 18, 30...)
    std::vector<Note> kickNotes = {
        *Note::create(*NoteId::create(101), *TickPosition::create(0), *Pitch::create(36),
                      *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{}),
    };
    auto kickRow = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(8), kickNotes);

    std::vector<Note> hatNotes = {
        *Note::create(*NoteId::create(102), *TickPosition::create(0), *Pitch::create(42),
                      *Velocity::create(90), FiniteGate{*TickDuration::create(2)}, *Iteration::create(2, 2)),
    };
    auto hatRow = *KitRow::create(*DrumRowId::create(2), *Pitch::create(42), *TickDuration::create(6), hatNotes);

    std::vector<KitRow> kitRows = {kickRow, hatRow};
    auto kitClip = *KitClip::create(*ClipId::create(20), *TickDuration::create(8), kitRows);
    std::vector<ClipDefinition> kitClips = {kitClip};
    auto kitTrack = *Track::create(*TrackId::create(2), TrackKind::Kit, kitClips);

    std::vector<Track> tracks = {synthTrack, kitTrack};
    std::vector<ClipId> sec0Clips = {*ClipId::create(10), *ClipId::create(20)};
    std::vector<ClipId> sec1Clips = {*ClipId::create(11), *ClipId::create(20)};
    std::vector<Section> sections = {
        *Section::create(*SectionId::create(0), 0, sec0Clips),
        *Section::create(*SectionId::create(1), 2, sec1Clips),
    };
    return *Project::create(tracks, sections);
}
} // namespace

TEST_GROUP(CoreProject) {};

TEST(CoreProject, AggregateValidationRejectsInvalidStructures) {
    // KitRow pitch mismatch
    std::vector<Note> wrongPitch = {
        *Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                      *Velocity::create(100), FiniteGate{*TickDuration::create(2)}, Always{}),
    };
    auto badRow = KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(8), wrongPitch);
    CHECK_FALSE(badRow.has_value());
    CHECK_TRUE(badRow.error() == ProjectError::PitchMismatch);

    // Track kind mismatch (SynthClip inside Kit track)
    auto synthClip = SynthClip{*Clip::create(*ClipId::create(1), *TickDuration::create(8), {})};
    std::vector<ClipDefinition> mixed = {synthClip};
    auto badTrack = Track::create(*TrackId::create(1), TrackKind::Kit, mixed);
    CHECK_FALSE(badTrack.has_value());
    CHECK_TRUE(badTrack.error() == ProjectError::TrackKindMismatch);

    // Two clips from same track in one section
    auto c1 = SynthClip{*Clip::create(*ClipId::create(1), *TickDuration::create(8), {})};
    auto c2 = SynthClip{*Clip::create(*ClipId::create(2), *TickDuration::create(8), {})};
    std::vector<ClipDefinition> twoClips = {c1, c2};
    auto t1 = *Track::create(*TrackId::create(1), TrackKind::Synth, twoClips);
    std::vector<Track> tracks = {t1};
    std::vector<ClipId> badSecClips = {*ClipId::create(1), *ClipId::create(2)};
    std::vector<Section> sections = {*Section::create(*SectionId::create(0), 0, badSecClips)};
    auto badProj = Project::create(tracks, sections);
    CHECK_FALSE(badProj.has_value());
    CHECK_TRUE(badProj.error() == ProjectError::MultipleClipsPerTrackInSection);
}

TEST(CoreProject, IndependentKitRowLoopsAndNofMIteration) {
    const auto project = makeSampleProject();
    auto sched = *RtProjectScheduler::create(project, 16, 64);
    CHECK_TRUE(sched.startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0)).has_value());

    const TrackTimedEvent dummy{*TrackId::create(1), *ClipId::create(10), std::nullopt,
                                TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                           *Pitch::create(0), *Velocity::create(1)}};
    std::vector<TrackTimedEvent> out(128, dummy);

    auto res = sched.stepInto(*AbsoluteTick::create(0), *AbsoluteTick::create(24), {}, out, {64, 16, 64});
    CHECK_TRUE(res.has_value());

    // Collect Kick (row 1, loop 8, Always -> ticks 0, 8, 16) and Hat (row 2, loop 6, 2-of-2 -> ticks 6, 18)
    std::vector<std::uint64_t> kickOnsets;
    std::vector<std::uint64_t> hatOnsets;
    for (std::size_t i = 0; i < res->eventCount; ++i) {
        const auto& ev = out[i];
        if (ev.event.kind != EventKind::On) continue;
        if (ev.drumRow == DrumRowId::create(1)) kickOnsets.push_back(ev.event.tick.value());
        if (ev.drumRow == DrumRowId::create(2)) hatOnsets.push_back(ev.event.tick.value());
    }
    CHECK_EQUAL(3u, kickOnsets.size());
    CHECK_EQUAL(0u, kickOnsets[0]);
    CHECK_EQUAL(8u, kickOnsets[1]);
    CHECK_EQUAL(16u, kickOnsets[2]);

    CHECK_EQUAL(2u, hatOnsets.size());
    CHECK_EQUAL(6u, hatOnsets[0]);
    CHECK_EQUAL(18u, hatOnsets[1]);
}

TEST(CoreProject, SectionLaunchAndViewVsPlaybackIndependenceP013) {
    const auto project = makeSampleProject();
    auto sched = *RtProjectScheduler::create(project, 16, 64);

    // 1. P013: Start from stopped in ArrangerView -> enters PlaybackMode::Arranger
    sched.navigateView(ViewMode::ArrangerView);
    CHECK_TRUE(sched.startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0)).has_value());
    CHECK_TRUE(sched.playbackMode() == PlaybackMode::Arranger);
    CHECK_FALSE(sched.activeSection().has_value());

    // 2. P013: Explicit section launch overrides Arranger -> Session even while view stays ArrangerView
    CHECK_TRUE(sched.requestSectionLaunch(*SectionId::create(0), *AbsoluteTick::create(4)).has_value());
    const TrackTimedEvent dummy{*TrackId::create(1), *ClipId::create(10), std::nullopt,
                                TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                           *Pitch::create(0), *Velocity::create(1)}};
    std::vector<TrackTimedEvent> out(128, dummy);
    auto step1 = sched.stepInto(*AbsoluteTick::create(0), *AbsoluteTick::create(8), {}, out, {64, 16, 64});
    CHECK_TRUE(step1.has_value());
    CHECK_TRUE(step1->sectionSwitched);
    CHECK_TRUE(sched.playbackMode() == PlaybackMode::Session);
    CHECK_TRUE(sched.viewMode() == ViewMode::ArrangerView); // View unchanged!
    CHECK_TRUE(sched.activeSection() == SectionId::create(0));

    // 3. P013: Navigating view while playing does NOT change playbackMode or activeSection
    sched.navigateView(ViewMode::ClipView);
    CHECK_TRUE(sched.playbackMode() == PlaybackMode::Session);
    CHECK_TRUE(sched.activeSection() == SectionId::create(0));

    // 4. Switch Section 0 -> Section 1 at tick 12: Clip 10 drone (pitch 48) MUST release at tick 12,
    //    Clip 11 (pitch 67) MUST start at tick 12, and shared Clip 20 (Kit) stays active!
    CHECK_TRUE(sched.requestSectionLaunch(*SectionId::create(1), *AbsoluteTick::create(12)).has_value());
    auto step2 = sched.stepInto(*AbsoluteTick::create(8), *AbsoluteTick::create(16), {}, out, {64, 16, 64});
    CHECK_TRUE(step2.has_value());
    CHECK_TRUE(step2->sectionSwitched);
    CHECK_TRUE(sched.activeSection() == SectionId::create(1));

    bool droneReleasedAt12 = false;
    bool clip11StartedAt12 = false;
    for (std::size_t i = 0; i < step2->eventCount; ++i) {
        const auto& ev = out[i];
        if (ev.clip == ClipId::create(10) && ev.event.kind == EventKind::Off &&
            ev.event.pitch == Pitch::create(48) && ev.event.tick == AbsoluteTick::create(12)) {
            droneReleasedAt12 = true;
        }
        if (ev.clip == ClipId::create(11) && ev.event.kind == EventKind::On &&
            ev.event.pitch == Pitch::create(67) && ev.event.tick == AbsoluteTick::create(12)) {
            clip11StartedAt12 = true;
        }
    }
    CHECK_TRUE(droneReleasedAt12);
    CHECK_TRUE(clip11StartedAt12);
}

TEST(CoreProject, ReversibleProjectClipEditUndoRedo) {
    const auto proj0 = makeSampleProject();
    std::vector<Note> editedNotes = {
        *Note::create(*NoteId::create(55), *TickPosition::create(2), *Pitch::create(72),
                      *Velocity::create(115), FiniteGate{*TickDuration::create(2)}, Always{}),
    };
    const auto replacement = SynthClip{*Clip::create(*ClipId::create(11), *TickDuration::create(8), editedNotes)};
    auto change = replaceProjectClip(proj0, *TrackId::create(1), replacement);
    CHECK_TRUE(change.has_value());
    CHECK_FALSE(change->after == proj0);

    auto undone = undoProjectChange(change->after, *change);
    CHECK_TRUE(undone.has_value());
    CHECK_TRUE(*undone == proj0);

    // Stale undo rejected
    auto staleUndo = undoProjectChange(proj0, *change);
    CHECK_FALSE(staleUndo.has_value());
    CHECK_TRUE(staleUndo.error() == ProjectError::StaleProject);

    auto redone = redoProjectChange(*undone, *change);
    CHECK_TRUE(redone.has_value());
    CHECK_TRUE(*redone == change->after);
}
