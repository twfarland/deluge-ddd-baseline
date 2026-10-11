// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include <algorithm>
#include "CppUTest/TestHarness.h"
using namespace performance_fixture;
namespace {
Condition fresh(int p) { return FreshPercent{*Percent::create(p)}; }
Condition latch(int p) { return LatchedPercent{*Percent::create(p)}; }
void rejected(ClipPlayer& p, std::uint64_t end, SchedulingLimits limits, PlaybackError error,
              std::span<const int> tickets = {}) {
    const auto before = p.state();
    const auto snapshot = p.snapshot();
    auto r = p.scheduleBounded(before.cursor, tick(end), tickets, limits);
    CHECK_FALSE(r.has_value());
    if (!r) LONGS_EQUAL(static_cast<int>(error), static_cast<int>(r.error()));
    CHECK(p.state() == before); CHECK(p.snapshot() == snapshot);
}
}
TEST_GROUP(Bounded) {};
TEST(Bounded, ZeroEmptyAndIdleWindowsAndMaximumCounts) {
    auto p = player(clip());
    auto empty = p.scheduleBounded(tick(0), tick(0), {}, {0,0,0});
    CHECK(empty.has_value()); CHECK(empty->events.empty()); LONGS_EQUAL(0, empty->ticketsConsumed);
    auto huge = p.scheduleBounded(tick(0), tick(UINT64_MAX), {}, {0,0,0});
    CHECK(huge.has_value()); CHECK(huge->events.empty()); CHECK(p.state().cursor == tick(UINT64_MAX));
    const std::array notes{note(1,0,1)}; auto q = player(clip(notes));
    const auto max = SIZE_MAX;
    auto r = q.scheduleBounded(tick(0),tick(2),{}, {max,max,max});
    CHECK(r.has_value()); LONGS_EQUAL(2,r->events.size());
}
TEST(Bounded, EventsZeroExactAndOneBelowIncludingReleaseOnly) {
    const std::array notes{note(1,0,1)}; auto p = player(clip(notes));
    rejected(p,2,{0,1,2},PlaybackError::EventLimit);
    rejected(p,2,{1,1,2},PlaybackError::EventLimit); // staged On then blocked Off
    auto r = p.scheduleBounded(tick(0),tick(2),{}, {2,1,2});
    CHECK(r.has_value()); LONGS_EQUAL(2,r->events.size()); CHECK(p.state().sounding.empty());
    auto q = player(clip(notes)); CHECK(q.schedule(tick(0),tick(1)).has_value());
    rejected(q,2,{0,1,1},PlaybackError::EventLimit);
    rejected(q,2,{1,1,0},PlaybackError::DueTickLimit);
    auto off = q.scheduleBounded(tick(1),tick(2),{}, {1,1,1});
    CHECK(off.has_value()); CHECK(off->events.front().kind == EventKind::Off);
}
TEST(Bounded, SoundingZeroExactAndOneBelowSimultaneousOnsets) {
    const std::array notes{note(2,0,5,64),note(1,0,5)}; auto p = player(clip(notes));
    rejected(p,1,{2,0,1},PlaybackError::SoundingLimit);
    rejected(p,1,{2,1,1},PlaybackError::SoundingLimit);
    auto r = p.scheduleBounded(tick(0),tick(1),{}, {2,2,1});
    CHECK(r.has_value()); LONGS_EQUAL(2,p.state().sounding.size());
    CHECK(r->events[0].identity.note == *NoteId::create(1));
}
TEST(Bounded, DueTicksZeroExactAndOneBelow) {
    const std::array notes{note(1,0,1)}; auto p = player(clip(notes));
    rejected(p,2,{2,1,0},PlaybackError::DueTickLimit);
    rejected(p,2,{2,1,1},PlaybackError::DueTickLimit);
    auto r = p.scheduleBounded(tick(0),tick(2),{}, {2,1,2});
    CHECK(r.has_value()); LONGS_EQUAL(2,r->events.size());
}
TEST(Bounded, OversizedRetainedStateRejectedBeforeEvenEmptyOrReleaseWindow) {
    const std::array notes{note(1,0,1),drone()}; auto p = player(clip(notes));
    CHECK(p.schedule(tick(0),tick(1)).has_value());
    rejected(p,1,{0,1,0},PlaybackError::SoundingLimit);
    rejected(p,2,{10,1,10},PlaybackError::SoundingLimit); // cannot release to repair entry
    auto empty = p.scheduleBounded(tick(1),tick(1),{}, {0,2,0});
    CHECK(empty.has_value()); CHECK(empty->events.empty());
    auto r = p.scheduleBounded(tick(1),tick(2),{}, {1,2,1});
    CHECK(r.has_value()); LONGS_EQUAL(1,p.state().sounding.size());
}
TEST(Bounded, SameTickOffFreesSlotForOnAndCountsAsOneGroup) {
    const std::array notes{note(1,0,8)}; auto p = player(clip(notes));
    CHECK(p.scheduleBounded(tick(0),tick(8),{}, {1,1,1}).has_value());
    rejected(p,9,{1,1,1},PlaybackError::EventLimit);
    auto r = p.scheduleBounded(tick(8),tick(9),{}, {2,1,1});
    CHECK(r.has_value());
    const std::vector want{expected(8,EventKind::Off,1,0),expected(8,EventKind::On,1,8)};
    CHECK(r->events == want); LONGS_EQUAL(1,p.state().sounding.size());
}
TEST(Bounded, OverlappingFiniteOwnershipIsRetainedNotPerCallAllowance) {
    const std::array notes{note(1,0,19)}; auto p = player(clip(notes));
    CHECK(p.scheduleBounded(tick(0),tick(9),{}, {2,2,2}).has_value());
    rejected(p,17,{1,2,1},PlaybackError::SoundingLimit);
    auto r = p.scheduleBounded(tick(9),tick(17),{}, {1,3,1});
    CHECK(r.has_value()); LONGS_EQUAL(3,p.state().sounding.size());
    auto off = p.scheduleBounded(tick(17),tick(20),{}, {1,3,1});
    CHECK(off.has_value()); LONGS_EQUAL(2,p.state().sounding.size());
}
TEST(Bounded, SilentFreshFailuresConsumeWorkAndRetrySameImmutableScript) {
    const std::array notes{note(1,0,1,60,fresh(50))}; auto p = player(clip(notes));
    const std::array script{19,19,19};
    rejected(p,17,{0,0,0},PlaybackError::DueTickLimit,script);
    rejected(p,17,{0,0,2},PlaybackError::DueTickLimit,script);
    auto r = p.scheduleBounded(tick(0),tick(17),script,{0,0,3});
    CHECK(r.has_value()); CHECK(r->events.empty()); LONGS_EQUAL(3,r->ticketsConsumed);
    CHECK(p.state().history[9]->tick == tick(16)); CHECK(script == (std::array{19,19,19}));
}
TEST(Bounded, SilentIterationAndConditionalSustainStillCountWork) {
    const std::array finite{note(1,0,1,60,*Iteration::create(2,8))};
    auto p = player(clip(finite));
    rejected(p,8,{0,0,0},PlaybackError::DueTickLimit);
    auto r = p.scheduleBounded(tick(0),tick(8),{}, {0,0,1});
    CHECK(r.has_value()); CHECK(r->events.empty());
    const std::array notes{drone(2,fresh(50))}; auto q = player(clip(notes));
    rejected(q,17,{0,0,2},PlaybackError::DueTickLimit,std::array{19,19,19});
    auto silent = q.scheduleBounded(tick(0),tick(16),std::array{19,19},{0,0,2});
    CHECK(silent.has_value()); LONGS_EQUAL(2,silent->ticketsConsumed);
    auto on = q.scheduleBounded(tick(16),tick(UINT64_MAX),std::array{0},{1,1,1});
    CHECK(on.has_value()); LONGS_EQUAL(1,on->ticketsConsumed);
    LONGS_EQUAL(1,on->events.size());
}
TEST(Bounded, SustainedIdleSpanHasNoArtificialLoopWork) {
    const std::array notes{drone()}; auto p = player(clip(notes));
    CHECK(p.scheduleBounded(tick(0),tick(1),{}, {1,1,1}).has_value());
    auto r = p.scheduleBounded(tick(1),tick(UINT64_MAX),{}, {0,1,0});
    CHECK(r.has_value()); CHECK(r->events.empty()); LONGS_EQUAL(0,r->ticketsConsumed);
    LONGS_EQUAL(1,p.state().sounding.size());
}
TEST(Bounded, ValidationAndLimitPrecedence) {
    const std::array notes{drone()}; auto p = player(clip(notes));
    CHECK(p.schedule(tick(0),tick(1)).has_value()); const auto before = p.state();
    auto badWindow = p.scheduleBounded(tick(0),tick(0),std::array{20},{0,0,0});
    CHECK_FALSE(badWindow.has_value()); CHECK(badWindow.error() == PlaybackError::InvalidWindow);
    rejected(p,1,{0,0,0},PlaybackError::InvalidTicket,std::array{0,20}); // unused suffix
    rejected(p,1,{0,0,0},PlaybackError::SoundingLimit);
    CHECK(p.state() == before); CHECK(p.stop(tick(1)).has_value());
    rejected(p,1,{0,0,0},PlaybackError::Stopped,std::array{20});
    const std::array finite{note(1,0,1)}; auto q = player(clip(finite));
    rejected(q,1,{0,0,0},PlaybackError::DueTickLimit);
    rejected(q,1,{0,0,1},PlaybackError::EventLimit);
    rejected(q,1,{1,0,1},PlaybackError::SoundingLimit);
}
TEST(Bounded, TicketShortageAndOverflowAfterStagedEventsAreAtomic) {
    const std::array notes{note(1,0,1,60,fresh(50))}; auto p = player(clip(notes));
    rejected(p,9,{10,1,3},PlaybackError::InsufficientTickets,std::array{0});
    rejected(p,1,{0,0,1},PlaybackError::InsufficientTickets);
    rejected(p,1,{0,0,0},PlaybackError::DueTickLimit); // before draw
    const std::array overflow{note(1,0,1),note(2,1,8,64)};
    auto q = player(clip(overflow),UINT64_MAX-3);
    rejected(q,UINT64_MAX,{10,2,3},PlaybackError::TimeOverflow);
    rejected(q,UINT64_MAX,{1,2,3},PlaybackError::EventLimit); // earlier Off
    const std::array late{note(1,0,8)}; auto s = player(clip(late),UINT64_MAX-1);
    rejected(s,UINT64_MAX,{0,0,1},PlaybackError::TimeOverflow); // release calculation precedes On caps
}
TEST(Bounded, EachCapAfterEarlierEventsAndDrawsPreservesHistoryAndPendingHeads) {
    const std::array notes{note(1,0,12,60,fresh(50))};
    const auto c=clip(notes); const std::array script{0,0};
    auto p=player(c);
    // Tick 0 stages a draw and On; the next group at 8 cannot be committed.
    rejected(p,9,{1,2,2},PlaybackError::EventLimit,script);
    rejected(p,9,{2,1,2},PlaybackError::SoundingLimit,script);
    rejected(p,9,{2,2,1},PlaybackError::DueTickLimit,script);
    auto retry=p.scheduleBounded(tick(0),tick(9),script,{2,2,2}); CHECK(retry.has_value());
    auto u=player(c); auto want=u.schedule(tick(0),tick(9),script); CHECK(want.has_value());
    CHECK(retry->events == want->events); LONGS_EQUAL(2,retry->ticketsConsumed);
    CHECK(p.state() == u.state());
}
TEST(Bounded, PublicationDueReleaseFreesCapacityWithoutDuplicateOff) {
    const std::array notes{note(1,0,8)}; const auto c=clip(notes); auto p=player(c);
    CHECK(p.scheduleBounded(tick(0),tick(8),{}, {1,1,1}).has_value());
    auto published=publishClip(p,c,c,tick(8)); CHECK(published.has_value());
    const std::vector off{expected(8,EventKind::Off,1,0)};
    CHECK(published->releases == off); CHECK(published->player.state().sounding.empty());
    rejected(published->player,9,{0,1,1},PlaybackError::EventLimit);
    auto r=published->player.scheduleBounded(tick(8),tick(9),{}, {1,1,1}); CHECK(r.has_value());
    const std::vector on{expected(8,EventKind::On,1,8)};
    CHECK(r->events == on); LONGS_EQUAL(1,published->player.state().sounding.size());
    // Original publication input is untouched and still retains the old promise.
    LONGS_EQUAL(1,p.state().sounding.size()); CHECK(p.state().sounding[0].release == tick(8));
}
TEST(Bounded, MaximumHorizonAndOwnedBatchLifetime) {
    const std::array notes{note(1,0,1),note(2,7,1,64)};
    std::vector<TimedEvent> saved;
    {
        auto p = player(clip(notes),UINT64_MAX-7);
        auto r = p.scheduleBounded(tick(UINT64_MAX-7),tick(UINT64_MAX),{}, {2,1,2});
        CHECK(r.has_value()); saved = std::move(r->events);
        CHECK_FALSE(p.state().nextOnsets[0].has_value());
        CHECK(p.state().nextOnsets[1] == tick(UINT64_MAX));
        CHECK(p.stop(tick(UINT64_MAX)).has_value());
    }
    const std::vector want{expected(UINT64_MAX-7,EventKind::On,1,UINT64_MAX-7),
                           expected(UINT64_MAX-6,EventKind::Off,1,UINT64_MAX-7)};
    CHECK(saved == want);
}
TEST(Bounded, LargeCapsAndEverySplitMatchUnboundedConditionsAndOverlap) {
    const std::array notes{note(4,0,19,64,latch(30)),drone(3,fresh(50)),
        note(2,2,10,62,*Iteration::create(2,3)),note(1,0,9,60,fresh(30))};
    const auto c = clip(notes);
    std::array<int,64> script{};
    for (std::size_t i=0;i<script.size();++i) script[i] = i%3 == 0 ? 19 : 0;
    auto whole = player(c); auto want = whole.schedule(tick(0),tick(33),script); CHECK(want.has_value());
    for (std::uint64_t split=0;split<=33;++split) {
        auto p = player(c); std::vector<TimedEvent> trace;
        auto a = p.scheduleBounded(tick(0),tick(split),script,{100,20,100}); CHECK(a.has_value());
        append(trace,a->events);
        auto b = p.scheduleBounded(tick(split),tick(33),std::span(script).subspan(a->ticketsConsumed),{100,20,100});
        CHECK(b.has_value()); append(trace,b->events);
        CHECK(trace == want->events); CHECK(p.state() == whole.state());
        LONGS_EQUAL(want->ticketsConsumed,a->ticketsConsumed+b->ticketsConsumed);
    }
}
TEST(Bounded, FailedLargeWindowSmallerContiguousPrefixesAndLargerCapRetry) {
    const std::array notes{note(1,0,1,60,fresh(50))}; const auto c = clip(notes);
    const std::array script{0,19,0}; auto whole = player(c);
    auto want = whole.schedule(tick(0),tick(18),script); CHECK(want.has_value());
    auto p = player(c); rejected(p,18,{1,1,6},PlaybackError::EventLimit,script);
    std::vector<TimedEvent> trace; std::size_t consumed=0;
    for (auto w : std::array<std::array<std::uint64_t,2>,4>{{{0,1},{1,8},{8,16},{16,18}}}) {
        auto r = p.scheduleBounded(tick(w[0]),tick(w[1]),std::span(script).subspan(consumed),{2,1,2});
        CHECK(r.has_value()); append(trace,r->events); consumed += r->ticketsConsumed;
    }
    CHECK(trace == want->events); CHECK(p.state() == whole.state()); LONGS_EQUAL(want->ticketsConsumed,consumed);
    auto q = player(c); rejected(q,18,{4,1,4},PlaybackError::DueTickLimit,script);
    auto retry = q.scheduleBounded(tick(0),tick(18),script,{4,1,5}); CHECK(retry.has_value());
    CHECK(retry->events == want->events); CHECK(q.state() == whole.state());
}
TEST(Bounded, PublicationSequenceHistoryRetentionAndRetryEqualUnbounded) {
    const std::array beforeNotes{note(1,0,12,60,fresh(30)),drone(2)};
    const std::array afterNotes{note(3,4,1,64,latch(30)),note(1,0,2,60,fresh(30)),drone(2)};
    const auto before=clip(beforeNotes), after=clip(afterNotes);
    auto u=player(before), b=player(before);
    auto a=u.schedule(tick(0),tick(4),std::array{0}); CHECK(a.has_value());
    auto x=b.scheduleBounded(tick(0),tick(4),std::array{0},{2,2,1}); CHECK(x.has_value());
    CHECK(x->events == a->events);
    auto up=publishClip(u,before,after,tick(4)); auto bp=publishClip(b,before,after,tick(4));
    CHECK(up.has_value()); CHECK(bp.has_value()); CHECK(up->releases == bp->releases);
    CHECK(bp->player.state().history == b.state().history);
    rejected(bp->player,13,{1,3,10},PlaybackError::EventLimit,std::array{19});
    const auto script=std::array{19};
    auto want=up->player.schedule(tick(4),tick(13),script); CHECK(want.has_value());
    std::vector<TimedEvent> trace; std::size_t consumed=0;
    for (auto w : std::array<std::array<std::uint64_t,2>,3>{{{4,8},{8,12},{12,13}}}) {
        auto r=bp->player.scheduleBounded(tick(w[0]),tick(w[1]),std::span(script).subspan(consumed),{4,3,4});
        CHECK(r.has_value()); append(trace,r->events); consumed+=r->ticketsConsumed;
    }
    CHECK(trace == want->events); CHECK(bp->player.state() == up->player.state());
    LONGS_EQUAL(want->ticketsConsumed,consumed);
    // The retained old deadline was released by scheduling, not rewritten to 2.
    CHECK(std::find(trace.begin(),trace.end(),expected(12,EventKind::Off,1,0)) != trace.end());
    auto drain=publishClip(bp->player,after,after,tick(13)); CHECK(drain.has_value());
    CHECK(drain->releases.empty());
}
