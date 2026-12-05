// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "project.hpp"
#include "CppUTest/TestHarness.h"
#include <vector>

using namespace deluge::core;

TEST_GROUP(CoreProjectZeroAllocation) {};

TEST(CoreProjectZeroAllocation, SteadyStateMultiTrackAndSectionLaunchPerformsZeroAllocations) {
    // Non-RT setup phase
    std::vector<Note> synthNotesA = {
        *Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                      *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{}),
        *Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(48),
                      *Velocity::create(70), SustainedLoop{}, Always{}),
    };
    auto c10 = SynthClip{*Clip::create(*ClipId::create(10), *TickDuration::create(8), synthNotesA)};
    std::vector<Note> synthNotesB = {
        *Note::create(*NoteId::create(3), *TickPosition::create(0), *Pitch::create(67),
                      *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{}),
    };
    auto c11 = SynthClip{*Clip::create(*ClipId::create(11), *TickDuration::create(8), synthNotesB)};
    std::vector<ClipDefinition> synthClips = {c10, c11};
    auto t1 = *Track::create(*TrackId::create(1), TrackKind::Synth, synthClips);

    std::vector<Note> kickNotes = {
        *Note::create(*NoteId::create(101), *TickPosition::create(0), *Pitch::create(36),
                      *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{}),
    };
    auto r1 = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(8), kickNotes);
    std::vector<Note> hatNotes = {
        *Note::create(*NoteId::create(102), *TickPosition::create(0), *Pitch::create(42),
                      *Velocity::create(90), FiniteGate{*TickDuration::create(2)}, *Iteration::create(2, 2)),
    };
    auto r2 = *KitRow::create(*DrumRowId::create(2), *Pitch::create(42), *TickDuration::create(6), hatNotes);
    std::vector<KitRow> kitRows = {r1, r2};
    auto c20 = *KitClip::create(*ClipId::create(20), *TickDuration::create(8), kitRows);
    std::vector<ClipDefinition> kitClips = {c20};
    auto t2 = *Track::create(*TrackId::create(2), TrackKind::Kit, kitClips);

    std::vector<Track> tracks = {t1, t2};
    std::vector<ClipId> s0 = {*ClipId::create(10), *ClipId::create(20)};
    std::vector<ClipId> s1 = {*ClipId::create(11), *ClipId::create(20)};
    std::vector<Section> sections = {
        *Section::create(*SectionId::create(0), 0, s0),
        *Section::create(*SectionId::create(1), 0, s1),
    };
    const auto project = *Project::create(tracks, sections);
    auto sched = *RtProjectScheduler::create(project, 16, 64);

    const TrackTimedEvent dummy{*TrackId::create(1), *ClipId::create(10), std::nullopt,
                                TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                           *Pitch::create(0), *Velocity::create(1)}};
    std::vector<TrackTimedEvent> outBuf(128, dummy);

    std::size_t totalEvents = 0;
    bool allOk = true;
    const std::size_t liveBefore = allocation_observer::live;
    std::size_t observed = 0;
    bool hit = false;

    {
        allocation_observer::Scope guard(1);
        if (!sched.startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0))) allOk = false;
        sched.navigateView(ViewMode::ClipView);
        // Verify zero-allocation multi-lane partial failure rollback + retry
        auto forcedPartial = sched.stepInto(
            *AbsoluteTick::create(0), *AbsoluteTick::create(4), {},
            std::span<TrackTimedEvent>(outBuf).subspan(0, 2), {64, 16, 64});
        if (forcedPartial.has_value()) allOk = false;

        if (!sched.requestSectionLaunch(*SectionId::create(1), *AbsoluteTick::create(12))) allOk = false;
        for (std::uint64_t t = 0; t < 24 && allOk; t += 4) {
            if (t == 12) {
                // Force post-section-launch failure rollback at [12, 16) with buffer of 1
                // (releases drone = 1, post-window fails -> atomic 0-alloc rollback)
                auto forcedLaunchRollback = sched.stepInto(
                    *AbsoluteTick::create(12), *AbsoluteTick::create(16), {},
                    std::span<TrackTimedEvent>(outBuf).subspan(0, 1), {64, 16, 64});
                if (forcedLaunchRollback.has_value()) allOk = false;
            }
            auto r = sched.stepInto(*AbsoluteTick::create(t), *AbsoluteTick::create(t + 4), {}, outBuf, {64, 16, 64});
            if (!r) allOk = false;
            else totalEvents += r->eventCount;
        }
        observed = allocation_observer::observed;
        hit = allocation_observer::hit;
    }

    const std::size_t liveAfter = allocation_observer::live;
    CHECK_TRUE(allOk);
    CHECK_EQUAL(0u, observed);
    CHECK_FALSE(hit);
    CHECK_EQUAL(liveBefore, liveAfter);
    CHECK_TRUE(totalEvents > 0);
    CHECK_TRUE(sched.activeSection() == SectionId::create(1));
}
