// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "CppUTest/TestHarness.h"
using namespace performance_fixture;
namespace {
Condition fresh(int p) { return FreshPercent{*Percent::create(p)}; }
Condition latch(int p) { return LatchedPercent{*Percent::create(p)}; }
ConditionOnset onset(int id, Condition c, int pitch = 60) {
    return {*Pitch::create(pitch), *NoteId::create(id), c};
}
auto eval(std::span<const ConditionOnset> g, std::span<const int> tickets,
          ConditionHistory h = {}, std::uint64_t t = 0, std::uint64_t repeat = 0) {
    return evaluateConditions(g, tick(t), repeat, h, tickets);
}
}
TEST_GROUP(Conditions) {};
TEST(Conditions, EveryExclusiveTicketDuplicateAndMixedWeightsStableLaneIdentityOrder) {
    for (const auto& weights : std::array<std::array<int, 3>, 3>{{{25,25,50}, {30,30,40}, {5,90,5}}}) {
        // Input permutation is not selection order; pitch lane precedes identity.
        const std::array g{onset(1, fresh(weights[2]), 72), onset(3, fresh(weights[0])), onset(4, fresh(weights[1]))};
        for (int ticket = 0; ticket < 20; ++ticket) {
            const std::array script{ticket}; auto r = eval(g, script); CHECK(r.has_value());
            LONGS_EQUAL(1, r->ticketsConsumed);
            for (int p = 5; p < 100; p += 5) {
                bool represented = false;
                for (int w : weights) if (w == p) represented = true;
                CHECK(r->history[p/5-1].has_value() == represented); // exclusive has no complements
            }
            int winner = ticket < weights[0]/5 ? 1 : ticket < (weights[0]+weights[1])/5 ? 2 : 0;
            for (int i = 0; i < 3; ++i) CHECK(r->passed[i] == (i == winner));
            for (int p : weights) {
                bool any = false;
                for (int i = 0; i < 3; ++i) {
                    auto f = std::get<FreshPercent>(g[i].condition);
                    if (f.percent.value() == p && r->passed[i]) any = true;
                }
                CHECK(r->history[p/5-1]->passed == any);
            }
        }
    }
    const std::array g{onset(2, fresh(50)), onset(1, fresh(50))};
    for (int ticket = 0; ticket < 20; ++ticket) {
        const std::array script{ticket}; auto r = eval(g, script); CHECK(r.has_value());
        CHECK(r->passed[1] == (ticket < 10)); CHECK(r->passed[0] == (ticket >= 10));
        CHECK(r->history[9]->passed); // any winner, not last writer
    }
}
TEST(Conditions, NonexclusiveSharedPercentagesAscendingDrawsAndDirectComplementCollisions) {
    const std::array g{onset(1, fresh(70)), onset(2, fresh(30)), onset(3, fresh(30))};
    for (int a : {0,19}) for (int b : {0,19}) {
        const std::array script{a,b}; auto r = eval(g, script); CHECK(r.has_value());
        // 70+30+30 is nonexclusive; 30 consumes first.
        CHECK(r->passed[0] == (b == 0)); CHECK(r->passed[1] == (a == 0));
        CHECK(r->passed[2] == r->passed[1]); LONGS_EQUAL(2, r->ticketsConsumed);
        CHECK(r->history[5]->passed == (a == 0)); CHECK(r->history[13]->passed == (b == 0));
    }
}
TEST(Conditions, MixedNonmembersDoNotVetoExclusiveAndLatchUsesPreTickSnapshot) {
    const std::array g{onset(1, fresh(40)), onset(2, fresh(60)), onset(3, Always{}),
        onset(4, *Iteration::create(1,2)), onset(5, *Iteration::create(2,2)), onset(6, latch(40))};
    const std::array script{0,19}; auto r = eval(g, script); CHECK(r.has_value());
    LONGS_EQUAL(2, r->ticketsConsumed); CHECK(r->passed[0]); CHECK_FALSE(r->passed[1]);
    CHECK(r->passed[2]); CHECK(r->passed[3]); CHECK_FALSE(r->passed[4]); CHECK_FALSE(r->passed[5]);
    CHECK(r->history[7]->passed); // fresh overrides failed fallback
    auto known = eval(g, std::array{19}, r->history, 1); CHECK(known.has_value());
    CHECK(known->passed[5]); LONGS_EQUAL(1, known->ticketsConsumed);
    auto same = eval(g, script, r->history, 0); CHECK(same.has_value());
    CHECK_FALSE(same->passed[5]); LONGS_EQUAL(2, same->ticketsConsumed);
}
TEST(Conditions, ColdLatchSharingAscendingFallbackComplementAndFiftySelfFollow) {
    const std::array g{onset(1,latch(70)), onset(2,latch(30)), onset(3,latch(70))};
    auto cold = eval(g, std::array{19,0}); CHECK(cold.has_value());
    CHECK(cold->passed[0]); CHECK_FALSE(cold->passed[1]); CHECK(cold->passed[2]);
    LONGS_EQUAL(2,cold->ticketsConsumed);
    for (int ticket : {0,19}) {
        const std::array f{onset(1,fresh(70))}; auto first = eval(f,std::array{ticket}); CHECK(first.has_value());
        auto second = eval(g,{},first->history,8); CHECK(second.has_value());
        CHECK(second->passed[0] == (ticket == 0)); CHECK(second->passed[1] == (ticket != 0));
        CHECK(second->history == first->history); LONGS_EQUAL(0,second->ticketsConsumed);
        const std::array fifty{onset(1,latch(50))}; auto a = eval(fifty,std::array{ticket}); CHECK(a.has_value());
        auto b = eval(fifty,{},a->history,8); CHECK(b.has_value()); CHECK(b->passed == a->passed);
    }
}
TEST(Conditions, AllThirtyFiveIterationAlternativesNoDrawsIncludingLargeIndex) {
    int count = 0;
    for (int m = 2; m <= 8; ++m) for (int n = 1; n <= m; ++n) {
        ++count; const std::array g{onset(1,*Iteration::create(n,m))};
        for (std::uint64_t index = 0; index < 2u*static_cast<unsigned>(m); ++index) {
            auto r = eval(g,{}, {},0,index); CHECK(r.has_value());
            CHECK(r->passed[0] == (index % m == static_cast<unsigned>(n-1)));
            LONGS_EQUAL(0,r->ticketsConsumed); CHECK(r->history == ConditionHistory{});
        }
        auto r = eval(g,{}, {},0,UINT64_MAX); CHECK(r.has_value());
        CHECK(r->passed[0] == (UINT64_MAX % m == static_cast<unsigned>(n-1)));
    }
    LONGS_EQUAL(35,count);
}
TEST(Conditions, EveryIterationAlternativeForwardPlayerUsesClipRepeatIndex) {
    for (int m = 2; m <= 8; ++m) for (int n = 1; n <= m; ++n) {
        const std::array notes{note(1,3,1,60,*Iteration::create(n,m))};
        auto p = player(clip(notes),11); auto r = p.schedule(tick(11),tick(11+16*m)); CHECK(r.has_value());
        LONGS_EQUAL(4,r->size());
        for (int cycle = 0; cycle < 2; ++cycle) {
            CHECK(r->at(2*cycle).tick == tick(14+8*(n-1+cycle*m)));
            CHECK(r->at(2*cycle).kind == EventKind::On);
            CHECK(r->at(2*cycle+1).tick == tick(15+8*(n-1+cycle*m)));
        }
    }
}
TEST(Conditions, ConditionalDroneRetriesThenStopsDrawingAndIterationResets) {
    const std::array notes{drone(1,fresh(50))}; auto p = player(clip(notes));
    auto a = p.schedule(tick(0),tick(8),std::array{19}); CHECK(a.has_value()); CHECK(a->events.empty());
    auto b = p.schedule(tick(8),tick(9),std::array{0}); CHECK(b.has_value()); LONGS_EQUAL(1,b->events.size());
    auto c = p.schedule(tick(9),tick(UINT64_MAX),{}); CHECK(c.has_value()); CHECK(c->events.empty());
    LONGS_EQUAL(0,c->ticketsConsumed); CHECK(p.state().history[9]->tick == tick(8));
    CHECK(p.stop(tick(UINT64_MAX)).has_value()); CHECK(p.state().history == ConditionHistory{});
    const std::array iter{drone(1,*Iteration::create(2,3))}; auto q = player(clip(iter));
    auto r = q.schedule(tick(0),tick(25)); CHECK(r.has_value()); LONGS_EQUAL(1,r->size()); CHECK(r->at(0).tick == tick(8));
    CHECK(q.restart(tick(25),activation(2)).has_value());
    CHECK(q.schedule(tick(25),tick(33))->empty());
    CHECK(q.schedule(tick(33),tick(34))->at(0).tick == tick(33));
}
TEST(Conditions, LoopHistoryResetAndInstanceIsolation) {
    const std::array notes{note(1,0,1,60,latch(70)), note(2,2,1,62,latch(30))}; const auto c = clip(notes);
    auto p = player(c); auto q = player(c,0,2);
    auto r = p.schedule(tick(0),tick(17),std::array{0}); CHECK(r.has_value()); LONGS_EQUAL(1,r->ticketsConsumed);
    CHECK(p.state().history[13]->tick == tick(0)); CHECK(q.state().history == ConditionHistory{});
    auto other = q.schedule(tick(0),tick(17),std::array{19}); CHECK(other.has_value());
    CHECK_FALSE(q.state().history[13]->passed); CHECK(p.state().history[13]->passed);
    CHECK(p.restart(tick(17),activation(3)).has_value()); CHECK(p.state().history == ConditionHistory{});
    auto retry = p.schedule(tick(17),tick(18)); CHECK_FALSE(retry.has_value());
    CHECK(retry.error() == PlaybackError::InsufficientTickets);
    CHECK(q.stop(tick(17)).has_value()); CHECK(q.state().history == ConditionHistory{});
}
TEST(Conditions, PartitionedAndUnsplitTraceFinalStateAndTicketConsumption) {
    const std::array notes{note(3,0,8,64,fresh(40)),note(1,0,8,60,fresh(60)),
        note(2,2,3,62,latch(40)),drone(4,*Iteration::create(2,3))}; const auto c = clip(notes);
    const std::array script{0,19,7,15,3,18,9,2,17,1};
    auto whole = player(c); auto want = whole.schedule(tick(0),tick(33),script); CHECK(want.has_value());
    for (std::uint64_t split = 0; split <= 33; ++split) {
        auto p = player(c); std::vector<TimedEvent> trace;
        auto a = p.schedule(tick(0),tick(split),script); CHECK(a.has_value()); append(trace,a->events);
        auto b = p.schedule(tick(split),tick(33),std::span(script).subspan(a->ticketsConsumed));
        CHECK(b.has_value()); append(trace,b->events); CHECK(trace == want->events);
        CHECK(p.state() == whole.state()); LONGS_EQUAL(want->ticketsConsumed,a->ticketsConsumed+b->ticketsConsumed);
    }
}
TEST(Conditions, FreshBeforeAscendingFallbackAndDirectFallbackBeforeComplements) {
    const std::array g{onset(1,latch(70)),onset(2,fresh(30)),onset(3,latch(30)),onset(4,latch(50))};
    // Fresh30, fallback30, fallback50, fallback70; fresh wins its collision.
    auto r = eval(g,std::array{0,19,19,0}); CHECK(r.has_value()); LONGS_EQUAL(4,r->ticketsConsumed);
    CHECK(r->passed[0]); CHECK(r->passed[1]); CHECK_FALSE(r->passed[2]); CHECK_FALSE(r->passed[3]);
    CHECK(r->history[5]->passed); CHECK(r->history[13]->passed); CHECK_FALSE(r->history[9]->passed);
    // Both direct 30 and 70 remain true, even though their complements disagree.
    const std::array only{onset(1,latch(30))}; auto fallback = eval(only,std::array{0}); CHECK(fallback.has_value());
    CHECK_FALSE(fallback->history[13]->passed);
}
TEST(Conditions, LatchedDroneRetriesFromLaterFreshHistoryThenNoReevaluation) {
    const std::array notes{drone(1,latch(70)),note(2,2,1,60,fresh(70))}; auto p = player(clip(notes));
    auto a = p.schedule(tick(0),tick(8),std::array{19,0}); CHECK(a.has_value());
    LONGS_EQUAL(2,a->ticketsConsumed); LONGS_EQUAL(2,a->events.size());
    auto b = p.schedule(tick(8),tick(10),{}); CHECK(b.has_value()); LONGS_EQUAL(1,b->events.size());
    CHECK(b->events[0].identity.note == *NoteId::create(1)); LONGS_EQUAL(0,b->ticketsConsumed);
    auto c = p.schedule(tick(10),tick(25),std::array{19,19}); CHECK(c.has_value());
    LONGS_EQUAL(2,c->ticketsConsumed); CHECK(c->events.empty());
    LONGS_EQUAL(1,p.state().sounding.size());
}
TEST(Conditions, UnitWindowPartitionsReplaySameScriptIncludingEmptyWindows) {
    const std::array notes{note(1,0,1,60,fresh(30)),note(2,0,1,62,fresh(30)),note(3,3,1,64,latch(70))};
    const std::array script{0,19,4,18,7}; auto whole = player(clip(notes));
    auto want = whole.schedule(tick(0),tick(33),script); CHECK(want.has_value());
    auto p = player(clip(notes)); std::size_t consumed = 0; std::vector<TimedEvent> trace;
    for (std::uint64_t t = 0; t < 33; ++t) {
        auto empty = p.schedule(tick(t),tick(t),std::span(script).subspan(consumed));
        CHECK(empty.has_value()); LONGS_EQUAL(0,empty->ticketsConsumed); CHECK(empty->events.empty());
        auto r = p.schedule(tick(t),tick(t+1),std::span(script).subspan(consumed)); CHECK(r.has_value());
        consumed += r->ticketsConsumed; append(trace,r->events);
    }
    CHECK(trace == want->events); CHECK(p.state() == whole.state()); LONGS_EQUAL(want->ticketsConsumed,consumed);
}
TEST(Conditions, RandomThenOverflowDoesNotCommitEarlierDrawHistoryOrOutput) {
    const std::array notes{note(1,0,1,60,fresh(50)),note(2,2,9)};
    auto p = player(clip(notes),UINT64_MAX-10); const auto before = p.state();
    auto r = p.schedule(tick(UINT64_MAX-10),tick(UINT64_MAX),std::array{0});
    CHECK_FALSE(r.has_value()); CHECK(r.error() == PlaybackError::TimeOverflow); CHECK(p.state() == before);
    auto retry = p.schedule(tick(UINT64_MAX-10),tick(UINT64_MAX-8),std::array{0});
    CHECK(retry.has_value()); LONGS_EQUAL(1,retry->ticketsConsumed); LONGS_EQUAL(2,retry->events.size());
}
TEST(Conditions, TicketShortageInvalidSuffixAndBatchErrorsAreAtomic) {
    const std::array notes{note(1,0,1,60,fresh(30)),note(2,2,1,62,latch(50))}; auto p = player(clip(notes));
    const auto before = p.state();
    for (const auto& script : std::array<std::vector<int>,4>{{{}, {0}, {0,20}, {0,-1}}}) {
        auto r = p.schedule(tick(0),tick(3),script); CHECK_FALSE(r.has_value()); CHECK(p.state() == before);
        CHECK(r.error() == (script.size() == 2 ? PlaybackError::InvalidTicket : PlaybackError::InsufficientTickets));
    }
    const std::array duplicate{onset(1,Always{}),onset(1,fresh(50))};
    auto d = eval(duplicate,std::array{0}); CHECK_FALSE(d.has_value()); CHECK(d.error() == PlaybackError::InvalidConditionBatch);
    ConditionHistory future{}; future[0] = HistoryOutcome{true,tick(1)};
    const std::array g{onset(1,Always{})}; CHECK_FALSE(eval(g,{},future).has_value());
    auto invalid = eval(g,std::array{20}); CHECK_FALSE(invalid.has_value()); CHECK(invalid.error() == PlaybackError::InvalidTicket);
    auto ok = p.schedule(tick(0),tick(3),std::array{0,0}); CHECK(ok.has_value()); LONGS_EQUAL(2,ok->ticketsConsumed);
}
