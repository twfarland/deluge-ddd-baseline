// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "project.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;

TEST_GROUP(Layer1RtZeroAlloc) {};

TEST(Layer1RtZeroAlloc, MaxRepeatsMuteAndStopPerformZeroAllocations) {
    const auto n1 = *Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)}, Always{});
    const auto n2 = *Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(72),
                                  *Velocity::create(90), FiniteGate{*TickDuration::create(2)}, Always{});
    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(4), std::array{n2});
    const auto tr = *Track::create(*TrackId::create(1), TrackKind::Synth,
                                   std::array<ClipDefinition, 2>{SynthClip{c1}, SynthClip{c2}});
    const auto s0 = *Section::create(*SectionId::create(0), 1, std::array{*ClipId::create(1)});
    const auto s1 = *Section::create(*SectionId::create(1), 1, std::array{*ClipId::create(2)});
    const auto proj = *Project::create(std::array{tr}, std::array{s0, s1});

    auto sched = *RtProjectScheduler::create(proj, 8, 32);
    std::vector<TrackTimedEvent> buf(64, TrackTimedEvent{
        *TrackId::create(1), *ClipId::create(1), std::nullopt,
        TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                   {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                   *Pitch::create(0), *Velocity::create(1)}});

    bool okStart = false, okStep = false, switched = false;
    bool failMuteWasLimit = false, okMute = false, okUnmute = false, okStop = false;
    std::size_t observedAllocs = 999;
    bool hitFail = true;

    // Arm observer to fail on the very first heap allocation (ordinal 1).
    // All CppUTest assertions stay strictly outside the armed scope.
    {
        allocation_observer::Scope guard(1);
        okStart = sched.startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0)).has_value();
        auto r = sched.stepInto(*AbsoluteTick::create(0), *AbsoluteTick::create(14), {}, buf, {32, 8, 32});
        okStep = r.has_value();
        switched = r.has_value() && r->sectionSwitched;
        auto failMute = sched.setTrackMuteInto(
            *TrackId::create(1), true, *AbsoluteTick::create(14), std::span<TrackTimedEvent>{});
        failMuteWasLimit = (!failMute.has_value() && failMute.error() == ProjectError::EventLimit);
        okMute = sched.setTrackMuteInto(*TrackId::create(1), true, *AbsoluteTick::create(14), buf).has_value();
        okUnmute = sched.setTrackMuteInto(*TrackId::create(1), false, *AbsoluteTick::create(14), buf).has_value();
        okStop = sched.stopInto(*AbsoluteTick::create(14), buf).has_value();
        observedAllocs = allocation_observer::observed;
        hitFail = allocation_observer::hit;
    }

    CHECK(okStart);
    CHECK(okStep);
    CHECK(switched);
    CHECK(failMuteWasLimit);
    CHECK(okMute);
    CHECK(okUnmute);
    CHECK(okStop);
    CHECK_EQUAL(0, observedAllocs);
    CHECK(!hitFail);
}
