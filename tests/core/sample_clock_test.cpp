// SPDX-License-Identifier: GPL-3.0-or-later
#include "sample_clock.hpp"
#include "performance_fixture.hpp"
#include <type_traits>
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace performance_fixture;
namespace {
SampleFrame frame(std::uint64_t n) { return *SampleFrame::create(n); }
SampleClock clockValue(std::uint64_t origin=0, std::uint64_t sample=0) {
    return {*SampleRate::create(8000),*BPM::create(999),*TicksPerQuarter::create(960),tick(origin),frame(sample)};
}
template<class T, class I> concept Accepts = requires(I i) { T::create(i); };
static_assert(!Accepts<SampleRate,bool> && !Accepts<BPM,double> && !Accepts<SampleFrame,char>);
static_assert(!std::is_convertible_v<SampleFrame,AbsoluteTick> && !std::is_same_v<SampleFrame,MusicalPosition>);
}
TEST_GROUP(SampleClockTests) {};
TEST(SampleClockTests, OriginalIntegerBoundaries) {
    CHECK(!SampleRate::create(-1)); CHECK(!SampleRate::create(7999)); CHECK(SampleRate::create(8000));
    CHECK(SampleRate::create(192000)); CHECK(!SampleRate::create(192001)); CHECK(!SampleRate::create(UINT64_MAX));
    CHECK(!BPM::create(0)); CHECK(BPM::create(1)); CHECK(BPM::create(999)); CHECK(!BPM::create(1000)); CHECK(!BPM::create(65537));
    CHECK(!TicksPerQuarter::create(-1)); CHECK(!TicksPerQuarter::create(0)); CHECK(TicksPerQuarter::create(1));
    CHECK(TicksPerQuarter::create(960)); CHECK(!TicksPerQuarter::create(961)); CHECK(!TicksPerQuarter::create(65537));
    CHECK(!SampleFrame::create(-1)); CHECK(SampleFrame::create(0)); CHECK(SampleFrame::create(UINT64_MAX));
    CHECK(SampleRate::create(static_cast<unsigned char>(255))==std::unexpected(ValidationError::OutOfRange));
    CHECK(BPM::create(static_cast<signed char>(1)));
}
TEST(SampleClockTests, LiteralFractionalAnchorsAndIntermediateOverflow) {
    const auto c=clockValue(42,10), before=c;
    for (const auto& pair : std::array<std::array<std::uint64_t,2>,7>{{{42,10},{43,10},{44,11},{45,11},{50,14},{58,18},{1000042,500510}}}) {
        auto result=c.map(tick(pair[0])); CHECK(result); CHECK(*result==frame(pair[1]));
    }
    // Independent integer oracle: floor(MAX*500/999), not a production helper.
    auto huge=clockValue().map(tick(UINT64_MAX)); CHECK(huge); CHECK(*huge==frame(9232604641496272079ULL));
    CHECK(c==before);
}
TEST(SampleClockTests, BeforeOriginAndFinalOverflow) {
    const auto c=clockValue(42,UINT64_MAX), before=c;
    CHECK(c.map(tick(41)).error()==SampleClockError::BeforeOrigin);
    CHECK(*c.map(tick(42))==frame(UINT64_MAX)); CHECK(*c.map(tick(43))==frame(UINT64_MAX));
    CHECK(c.map(tick(44)).error()==SampleClockError::TimeOverflow); CHECK(c==before);
    const SampleClock fast{*SampleRate::create(192000),*BPM::create(1),*TicksPerQuarter::create(1),tick(0),frame(0)};
    CHECK(fast.map(tick(UINT64_MAX)).error()==SampleClockError::TimeOverflow);
    CHECK(*clockValue(UINT64_MAX,UINT64_MAX).map(tick(UINT64_MAX))==frame(UINT64_MAX));
}
TEST(SampleClockTests, LongRunAbsoluteMappingWithoutDrift) {
    const SampleClock c{*SampleRate::create(44100),*BPM::create(137),*TicksPerQuarter::create(96),tick(0),frame(0)};
    CHECK(*c.map(tick(1000000))==frame(201186131));
    CHECK(*c.map(tick(1000000000))==frame(201186131386ULL));
    for(std::uint64_t t=0;t<10000;++t) CHECK(*c.map(tick(t))==frame(t*55125/274));
}
TEST(SampleClockTests, LimitsMalformedAndConversionErrorsPreserveInputs) {
    const auto c=clockValue(), beforeClock=c;
    const std::vector input{expected(0,EventKind::On,1,0),expected(2,EventKind::Off,1,0)}, before=input;
    CHECK(mapSampleEvents(c,{},0)->empty()); CHECK(mapSampleEvents(c,input,2));
    CHECK(mapSampleEvents(c,input,1).error()==SampleClockError::EventLimit);
    auto bad=input; bad[1].tick=tick(0); bad[0].tick=tick(2); bad[0].identity.onset=tick(2);
    CHECK(mapSampleEvents(c,bad,2).error()==SampleClockError::InvalidEvent);
    bad=input; bad[0].kind=static_cast<EventKind>(99);
    CHECK(mapSampleEvents(c,bad,0).error()==SampleClockError::EventLimit);
    CHECK(mapSampleEvents(c,bad,2).error()==SampleClockError::InvalidEvent);
    bad=input; bad[0].identity.onset=tick(1); CHECK(mapSampleEvents(c,bad,2).error()==SampleClockError::InvalidEvent);
    bad=input; bad[1].identity.onset=tick(3); CHECK(mapSampleEvents(c,bad,2).error()==SampleClockError::InvalidEvent);
    CHECK(mapSampleEvents(clockValue(1),input,2).error()==SampleClockError::BeforeOrigin);
    CHECK(mapSampleEvents(clockValue(0,UINT64_MAX),input,2).error()==SampleClockError::TimeOverflow);
    CHECK(input==before); CHECK(c==beforeClock); CHECK(*mapSampleEvents(c,input,2)==*mapSampleEvents(c,before,2));
}
TEST(SampleClockTests, CollisionsOwnedFullMetadataAndSourceDestruction) {
    auto owned=[] {
        auto first=expected(2,EventKind::On,1,2,-123,7);
        first.identity.musicalOccurrence=*MusicalPosition::create(987654321);
        first.velocity=*Velocity::create(127);
        auto second=first; second.tick=tick(3); second.kind=EventKind::Off;
        const std::array input{first,second,expected(3,EventKind::On,2,3,72,8)};
        const auto before=input;
        auto mapped=mapSampleEvents(clockValue(),input,3); CHECK(mapped); CHECK(input==before);
        return *mapped;
    }();
    const EventIdentity resumed{activation(7),*NoteId::create(1),tick(2),*MusicalPosition::create(987654321)};
    const std::vector<SampleEvent> want{{frame(1),EventKind::On,resumed,*Pitch::create(-123),*Velocity::create(127)},
        {frame(1),EventKind::Off,resumed,*Pitch::create(-123),*Velocity::create(127)},
        {frame(1),EventKind::On,{activation(8),*NoteId::create(2),tick(3)},*Pitch::create(72),*Velocity::create(90)}};
    CHECK(owned==want);
}
TEST(SampleClockTests, ActualResumeAndNormalPartitionEquivalence) {
    const auto authored=clip(std::array{note(1,0,12),drone()});
    const auto initial=player(authored); const auto before=initial.state();
    auto resumed=resumeClip(initial,tick(0),*MusicalPosition::create(10),activation(2),{8,8,8}); CHECK(resumed);
    auto mapped=mapSampleEvents(clockValue(),resumed->events,8); CHECK(mapped);
    for(std::size_t i=0;i<mapped->size();++i) {
        CHECK((*mapped)[i].identity==resumed->events[i].identity); CHECK((*mapped)[i].identity.musicalOccurrence);
        CHECK((*mapped)[i].pitch==resumed->events[i].pitch); CHECK((*mapped)[i].velocity==resumed->events[i].velocity);
    }
    CHECK(initial.state()==before); CHECK(initial.snapshot()==authored);
    auto whole=player(authored); auto events=whole.scheduleBounded(tick(0),tick(25),{}, {32,8,32}); CHECK(events);
    const auto golden=*mapSampleEvents(clockValue(),events->events,32);
    for(std::uint64_t split=0;split<=25;++split) {
        auto partial=player(authored);
        auto left=partial.scheduleBounded(tick(0),tick(split),{}, {32,8,32}); CHECK(left);
        auto right=partial.scheduleBounded(tick(split),tick(25),{}, {32,8,32}); CHECK(right);
        auto a=*mapSampleEvents(clockValue(),left->events,32), b=*mapSampleEvents(clockValue(),right->events,32);
        a.insert(a.end(),b.begin(),b.end()); CHECK(a==golden); CHECK(partial.state()==whole.state());
        CHECK(partial.snapshot()==whole.snapshot()); CHECK_EQUAL(events->ticketsConsumed,left->ticketsConsumed+right->ticketsConsumed);
    }
}
