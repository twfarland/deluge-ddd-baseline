// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "sample_clock.hpp"
#include "performance_fixture.hpp"
#include <optional>
#include <cstdio>
#include <new>
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace performance_fixture;
namespace ao=allocation_observer;
TEST_GROUP(SampleClockAllocation) {};
TEST(SampleClockAllocation, MapEvents) {
    const SampleClock clock{*SampleRate::create(8000),*BPM::create(999),*TicksPerQuarter::create(960),tick(0),*SampleFrame::create(10)};
    auto resumed=expected(2,EventKind::On,3,2,-7,9); resumed.identity.musicalOccurrence=*MusicalPosition::create(100);
    resumed.velocity=*Velocity::create(127);
    auto off=resumed; off.tick=tick(3); off.kind=EventKind::Off;
    const std::vector input{expected(0,EventKind::On,1,0),resumed,off,expected(3,EventKind::On,2,3,72)}, before=input;
    const auto beforeClock=clock;
    const std::vector<SampleEvent> golden{
        {*SampleFrame::create(10),EventKind::On,{activation(),*NoteId::create(1),tick(0)},*Pitch::create(60),*Velocity::create(90)},
        {*SampleFrame::create(11),EventKind::On,{activation(9),*NoteId::create(3),tick(2),*MusicalPosition::create(100)},*Pitch::create(-7),*Velocity::create(127)},
        {*SampleFrame::create(11),EventKind::Off,{activation(9),*NoteId::create(3),tick(2),*MusicalPosition::create(100)},*Pitch::create(-7),*Velocity::create(127)},
        {*SampleFrame::create(11),EventKind::On,{activation(),*NoteId::create(2),tick(3)},*Pitch::create(72),*Velocity::create(90)}};
    auto call=[&]{return mapSampleEvents(clock,input,4);};
    auto guard=[&]{return input==before && clock==beforeClock;};
    const auto outside=ao::live; std::size_t m=0;
    {
        using Result=decltype(call()); std::optional<Result> control;
        { ao::Scope scope; control.emplace(call()); }
        m=ao::observed; CHECK(m>0); CHECK(!ao::hit); CHECK(control->has_value()); CHECK(**control==golden); CHECK(guard());
        for(std::size_t ordinal=1;ordinal<=m;++ordinal) {
            const auto baseline=ao::live; std::optional<Result> failed; bool threw=false;
            try { ao::Scope scope(ordinal); failed.emplace(call()); } catch(const std::bad_alloc&) { threw=true; }
            CHECK(threw); CHECK(ao::hit); CHECK_EQUAL(ordinal,ao::observed); CHECK(!ao::armed); CHECK(!failed);
            CHECK_EQUAL(baseline,ao::live); CHECK(guard());
            auto retry=call(); CHECK(retry); CHECK(*retry==**control); CHECK(*retry==golden); CHECK(guard());
        }
        std::optional<Result> sentinel;
        { ao::Scope scope(m+1); sentinel.emplace(call()); }
        CHECK(!ao::hit); CHECK_EQUAL(m,ao::observed); CHECK(sentinel->has_value()); CHECK(**sentinel==**control); CHECK(guard());
    }
    CHECK_EQUAL(outside,ao::live);
    std::optional<decltype(call())> rejected;
    { ao::Scope scope(1); rejected.emplace(mapSampleEvents(clock,input,0)); }
    CHECK(!rejected->has_value()); CHECK(rejected->error()==SampleClockError::EventLimit);
    CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit); CHECK(!ao::armed); CHECK(guard());
    std::printf("\nALLOCATION_SWEEP {\"operation\":\"map-events\",\"allocations\":%zu,\"failures\":%zu,\"unchanged\":true,\"balanced\":true,\"sentinel\":true}\n",m,m);
}
