// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include <algorithm>
#include <memory>
#include <tuple>
#include <type_traits>
#include "CppUTest/TestHarness.h"
using namespace performance_fixture;
namespace {
Note altered(const Note& n, std::uint32_t onset, Articulation articulation, Condition condition = Always{}, int velocity = 40) {
    return *Note::create(n.id(), *TickPosition::create(onset), n.pitch(), *Velocity::create(velocity), articulation, condition);
}
void rejected(const ClipPlayer& p, const Clip& before, const Clip& after, std::uint64_t at, PublicationError error) {
    const auto state = p.state(); const auto snapshot = p.snapshot();
    auto r = publishClip(p, before, after, tick(at));
    CHECK_FALSE(r.has_value());
    if (!r) LONGS_EQUAL(static_cast<int>(error), static_cast<int>(r.error()));
    CHECK(p.state() == state); CHECK(p.snapshot() == snapshot);
}
static_assert(!std::is_copy_assignable_v<Clip>);
static_assert(!std::is_move_assignable_v<ClipPlayer>);
}
TEST_GROUP(Publication) {};
TEST(Publication, DueRemovedPitchAndKindReleaseInOldLaneOrderOnce) {
    const std::array notes{drone(4), note(3, 0, 10, 62), note(2, 0, 10, 61), note(1, 0, 4)};
    const auto before = clip(notes); auto p = player(before);
    CHECK(p.schedule(tick(0), tick(4)).has_value()); const auto old = p.state();
    const std::array changed{note(1, 0, 4), note(2, 0, 10, 65), note(4, 0, 10, 72)};
    const auto after = clip(changed);
    auto r = publishClip(p, before, after, tick(4)); CHECK(r.has_value());
    const std::vector want{expected(4, EventKind::Off, 1, 0), expected(4, EventKind::Off, 2, 0, 61),
        expected(4, EventKind::Off, 3, 0, 62), expected(4, EventKind::Off, 4, 0, 72)};
    CHECK(r->releases == want); CHECK(r->player.state().sounding.empty()); CHECK(p.state() == old);
    auto again = publishClip(r->player, after, after, tick(4)); CHECK(again.has_value()); CHECK(again->releases.empty());
    auto next = again->player.schedule(tick(4), tick(9)); CHECK(next.has_value());
    const std::vector ons{expected(8, EventKind::On, 1, 8), expected(8, EventKind::On, 2, 8, 65), expected(8, EventKind::On, 4, 8, 72)};
    CHECK(*next == ons);
}
TEST(Publication, RemovedOverlapsReleaseInOriginalOnsetOrderAndUndoDoesNotRestoreVoices) {
    const std::array notes{note(1, 0, 19)}; const auto before = clip(notes); const auto after = clip();
    auto p = player(before); CHECK(p.schedule(tick(0), tick(17)).has_value());
    auto r = publishClip(p, before, after, tick(17)); CHECK(r.has_value());
    const std::vector want{expected(17, EventKind::Off, 1, 0), expected(17, EventKind::Off, 1, 8), expected(17, EventKind::Off, 1, 16)};
    CHECK(r->releases == want);
    auto undo = publishClip(r->player, after, before, tick(17)); CHECK(undo.has_value());
    CHECK(undo->releases.empty()); CHECK(undo->player.state().sounding.empty());
    auto e = undo->player.schedule(tick(17), tick(25)); CHECK(e.has_value());
    const std::vector on{expected(24, EventKind::On, 1, 24)}; CHECK(*e == on);
}
TEST(Publication, PitchChangedConditionalSustainRetriesWithOldPairingReleased) {
    const std::array notes{drone()}; const auto before = clip(notes); auto p = player(before);
    CHECK(p.schedule(tick(0), tick(3)).has_value());
    const auto replacement = *Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(74),
        *Velocity::create(90), SustainedLoop{}, LatchedPercent{*Percent::create(50)});
    const std::array changed{replacement}; const auto after = clip(changed);
    auto r = publishClip(p, before, after, tick(3)); CHECK(r.has_value());
    const std::vector off{expected(3, EventKind::Off, 2, 0, 72)}; CHECK(r->releases == off);
    const std::array fail{19}; auto a = r->player.schedule(tick(3), tick(9), fail); CHECK(a.has_value());
    CHECK(a->events.empty()); LONGS_EQUAL(1, a->ticketsConsumed);
    auto b = r->player.schedule(tick(9), tick(17), {}); CHECK(b.has_value()); CHECK(b->events.empty()); LONGS_EQUAL(0, b->ticketsConsumed);
    // Known failed latch remains failed; publication cannot clear it.
    auto again = publishClip(r->player, after, after, tick(17)); CHECK(again.has_value());
    CHECK(again->player.state().history == r->player.state().history);
}
TEST(Publication, OverflowRejectsEvenAfterPrivatelyStagingRelease) {
    const std::array notes{drone()}; const auto before = clip(notes); auto p = player(before, UINT64_MAX - 2);
    CHECK(p.schedule(tick(UINT64_MAX - 2), tick(UINT64_MAX - 1)).has_value());
    const std::array changed{note(1, 3, 1)}; const auto after = clip(changed);
    rejected(p, before, after, UINT64_MAX - 1, PublicationError::TimeOverflow);
    const auto state = p.state(); LONGS_EQUAL(1, state.sounding.size());
}
TEST(Publication, OverlappingFinitePropertiesRetainEveryOriginalDeadlineAndVelocity) {
    const auto n = note(1, 0, 19); const std::array notes{n}; const auto before = clip(notes);
    auto p = player(before); CHECK(p.schedule(tick(0), tick(17)).has_value());
    const std::array changed{altered(n, 2, FiniteGate{*TickDuration::create(2)}, *Iteration::create(1, 2))};
    const auto after = clip(changed); auto r = publishClip(p, before, after, tick(17)); CHECK(r.has_value());
    CHECK(r->releases.empty()); CHECK(r->player.state().sounding == p.state().sounding);
    auto events = r->player.schedule(tick(17), tick(28)); CHECK(events.has_value());
    auto newOn = expected(18, EventKind::On, 1, 18); newOn.velocity = *Velocity::create(40);
    auto newOff = newOn; newOff.kind = EventKind::Off; newOff.tick = tick(20);
    const std::vector want{newOn, expected(19, EventKind::Off, 1, 0), newOff, expected(27, EventKind::Off, 1, 8)};
    CHECK(*events == want); LONGS_EQUAL(1, r->player.state().sounding.size());
    CHECK(r->player.state().sounding[0].release == tick(35));
}
TEST(Publication, SustainedPropertyEditsSuppressDrawsAndRetrigger) {
    const auto n = drone(); const std::array notes{n}; const auto before = clip(notes);
    auto p = player(before, 100, 7); CHECK(p.schedule(tick(100), tick(103)).has_value());
    const std::array changed{altered(n, 0, SustainedLoop{}, FreshPercent{*Percent::create(50)})};
    const auto after = clip(changed); auto r = publishClip(p, before, after, tick(103)); CHECK(r.has_value());
    CHECK(r->releases.empty()); CHECK(r->player.state() == p.state());
    auto e = r->player.schedule(tick(103), tick(200), {}); CHECK(e.has_value()); CHECK(e->events.empty()); LONGS_EQUAL(0, e->ticketsConsumed);
    auto off = r->player.stop(tick(200)); CHECK(off.has_value());
    const std::vector want{expected(200, EventKind::Off, 2, 100, 72, 7)}; CHECK(*off == want);
    CHECK(r->player.restart(tick(200), activation(8)).has_value());
    const std::array script{0}; auto on = r->player.schedule(tick(200), tick(201), script); CHECK(on.has_value());
    auto wanted = expected(200, EventKind::On, 2, 200, 72, 8); wanted.velocity = *Velocity::create(40);
    const std::vector newTrace{wanted}; CHECK(on->events == newTrace); LONGS_EQUAL(1, on->ticketsConsumed);
}
TEST(Publication, NewlyInsertedConditionalSustainRetriesThenSuppresses) {
    const auto before = clip(); auto p = player(before); CHECK(p.schedule(tick(0), tick(3)).has_value());
    const std::array notes{drone(2, FreshPercent{*Percent::create(50)})}; const auto after = clip(notes);
    auto r = publishClip(p, before, after, tick(3)); CHECK(r.has_value()); CHECK(r->releases.empty());
    const std::array script{19, 0}; auto e = r->player.schedule(tick(3), tick(33), script); CHECK(e.has_value());
    const std::vector want{expected(16, EventKind::On, 2, 16, 72)}; CHECK(e->events == want); LONGS_EQUAL(2, e->ticketsConsumed);
    auto retained = publishClip(r->player, after, after, tick(33)); CHECK(retained.has_value());
    CHECK(retained->player.state() == r->player.state());
}
TEST(Publication, FiniteToSustainReleasesOldAndReplacementFirstSoundsAtNextHead) {
    const std::array oldNotes{note(2, 0, 19, 72)}; const auto before = clip(oldNotes);
    auto p = player(before); CHECK(p.schedule(tick(0), tick(3)).has_value());
    const std::array notes{drone(2, *Iteration::create(2, 2))}; const auto after = clip(notes);
    auto r = publishClip(p, before, after, tick(3)); CHECK(r.has_value());
    const std::vector off{expected(3, EventKind::Off, 2, 0, 72)}; CHECK(r->releases == off);
    auto e = r->player.schedule(tick(3), tick(25)); CHECK(e.has_value());
    const std::vector on{expected(8, EventKind::On, 2, 8, 72)}; CHECK(*e == on);
}
TEST(Publication, BeforeEqualAfterCursorAlignWithoutRetroactiveHeadsAndIgnoreInputOrder) {
    const auto before = clip(); auto p = player(before, 100); CHECK(p.schedule(tick(100), tick(111)).has_value());
    const std::array notes{note(3, 5, 1, 62), note(1, 1, 1), note(2, 3, 1, 61)};
    const std::array reordered{notes[1], notes[2], notes[0]};
    const auto after = clip(notes); const auto sorted = clip(reordered);
    auto a = publishClip(p, before, after, tick(111)); auto b = publishClip(p, before, sorted, tick(111));
    CHECK(a.has_value()); CHECK(b.has_value());
    const std::vector<std::optional<AbsoluteTick>> pending{tick(113), tick(117), tick(111)};
    CHECK(a->player.state().nextOnsets == pending);
    auto ea = a->player.schedule(tick(111), tick(120)); auto eb = b->player.schedule(tick(111), tick(120));
    CHECK(ea.has_value()); CHECK(eb.has_value()); CHECK(*ea == *eb);
    const std::vector want{expected(111, EventKind::On, 2, 111, 61), expected(112, EventKind::Off, 2, 111, 61),
        expected(113, EventKind::On, 3, 113, 62), expected(114, EventKind::Off, 3, 113, 62),
        expected(117, EventKind::On, 1, 117), expected(118, EventKind::Off, 1, 117), expected(119, EventKind::On, 2, 119, 61)};
    CHECK(*ea == want);
}
TEST(Publication, CheckedInitialOverflowExhaustedHorizonAndMaxPending) {
    const auto before = clip(); auto p = player(before, UINT64_MAX - 2);
    CHECK(p.schedule(tick(UINT64_MAX - 2), tick(UINT64_MAX)).has_value());
    const std::array overflow{note(1, 3, 1)};
    rejected(p, before, clip(overflow), UINT64_MAX, PublicationError::TimeOverflow);
    const std::array exhausted{note(1, 1, 1)};
    auto a = publishClip(p, before, clip(exhausted), tick(UINT64_MAX)); CHECK(a.has_value());
    CHECK(!a->player.state().nextOnsets[0]);
    const std::array max{note(1, 2, 1)};
    auto b = publishClip(p, before, clip(max), tick(UINT64_MAX)); CHECK(b.has_value());
    CHECK(b->player.state().nextOnsets[0] == tick(UINT64_MAX));
    CHECK(b->player.schedule(tick(UINT64_MAX), tick(UINT64_MAX))->empty());
    // Huge distance calculated directly, not loop traversal.
    auto empty = player(before); CHECK(empty.schedule(tick(0), tick(UINT64_MAX)).has_value());
    auto c = publishClip(empty, before, clip(exhausted), tick(UINT64_MAX)); CHECK(c.has_value()); CHECK(!c->player.state().nextOnsets[0]);
}
TEST(Publication, FutureFiniteOffOverflowRemainsAtomicScheduleError) {
    const auto before = clip(); auto p = player(before, UINT64_MAX - 2);
    const std::array notes{note(1, 1, 3)}; const auto after = clip(notes);
    auto r = publishClip(p, before, after, tick(UINT64_MAX - 2)); CHECK(r.has_value()); const auto old = r->player.state();
    auto e = r->player.schedule(tick(UINT64_MAX - 2), tick(UINT64_MAX)); CHECK_FALSE(e.has_value());
    CHECK(e.error() == PlaybackError::TimeOverflow); CHECK(r->player.state() == old);
}
TEST(Publication, GuardsHaveDocumentedPrecedenceAndPreserveInputs) {
    const std::array notes{note(1, 0, 4)}; const auto before = clip(notes); auto p = player(before);
    const auto wrong = *Clip::create(*ClipId::create(2), before.loopLength(), notes);
    rejected(p, wrong, wrong, 1, PublicationError::InvalidCursor);
    rejected(p, wrong, before, 0, PublicationError::WrongClip);
    rejected(p, before, wrong, 0, PublicationError::WrongClip);
    rejected(p, clip(), before, 0, PublicationError::StaleClip);
    rejected(p, before, clip(notes, 16), 0, PublicationError::LoopResize);
    CHECK(p.stop(tick(0)).has_value());
    rejected(p, before, before, 1, PublicationError::InvalidCursor);
    rejected(p, clip(), before, 0, PublicationError::StaleClip);
    rejected(p, before, clip(notes, 16), 0, PublicationError::Stopped);
}
TEST(Publication, OwnedSnapshotAndSemanticRestorationAcceptedWithoutMutatingSuccessInput) {
    const auto before = clip(); auto p = player(before); const auto old = p.state();
    auto r = [&] { const std::array notes{note(1, 0, 4)}; return publishClip(p, before, clip(notes), tick(0)); }();
    CHECK(r.has_value()); CHECK(p.state() == old); CHECK(p.snapshot() == before);
    const std::array notes{note(1, 0, 4)}; CHECK(r->player.snapshot() == clip(notes));
    auto undo = publishClip(r->player, clip(notes), before, tick(0)); CHECK(undo.has_value());
    auto redo = publishClip(undo->player, before, clip(notes), tick(0)); CHECK(redo.has_value());
    CHECK(redo->releases.empty()); CHECK(redo->player.state() == r->player.state());
    auto e = redo->player.schedule(tick(0), tick(1)); CHECK(e.has_value()); LONGS_EQUAL(1, e->size());
}
TEST(Publication, HistoryPhaseActivationAndExactSubsequentTicketConsumption) {
    const std::array notes{note(1, 0, 1, 60, FreshPercent{*Percent::create(50)})}; const auto before = clip(notes);
    auto p = player(before, 100, 9); const std::array first{0};
    auto initial = p.schedule(tick(100), tick(108), first); CHECK(initial.has_value()); LONGS_EQUAL(1, initial->ticketsConsumed);
    const std::array changed{note(1, 0, 1, 60, LatchedPercent{*Percent::create(50)}),
        note(2, 0, 1, 61, *Iteration::create(2, 2)), note(3, 2, 1, 62, FreshPercent{*Percent::create(25)})};
    const auto after = clip(changed); auto r = publishClip(p, before, after, tick(108)); CHECK(r.has_value());
    CHECK(r->player.state().history == p.state().history); CHECK(r->player.state().activation == activation(9));
    CHECK(r->player.state().origin == tick(100)); CHECK(r->player.state().cursor == tick(108));
    const std::array script{19}; auto e = r->player.schedule(tick(108), tick(111), script); CHECK(e.has_value()); LONGS_EQUAL(1, e->ticketsConsumed);
    const std::vector want{expected(108, EventKind::On, 1, 108, 60, 9), expected(108, EventKind::On, 2, 108, 61, 9),
        expected(109, EventKind::Off, 1, 108, 60, 9), expected(109, EventKind::Off, 2, 108, 61, 9)};
    CHECK(e->events == want); CHECK(r->player.state().history[9] == p.state().history[9]);
}
TEST(Publication, IdenticalPublicationDrainsDueOnlyAndAllowsCursorOnsetAfterOff) {
    const std::array notes{note(1, 0, 8), drone()}; const auto c = clip(notes); auto p = player(c);
    CHECK(p.schedule(tick(0), tick(8)).has_value());
    auto r = publishClip(p, c, c, tick(8)); CHECK(r.has_value());
    const std::vector off{expected(8, EventKind::Off, 1, 0)}; CHECK(r->releases == off);
    auto e = r->player.schedule(tick(8), tick(9)); CHECK(e.has_value());
    const std::vector on{expected(8, EventKind::On, 1, 8)}; CHECK(*e == on);
    auto same = publishClip(r->player, c, c, tick(9)); CHECK(same.has_value()); CHECK(same->releases.empty()); CHECK(same->player.state() == r->player.state());
}
TEST(Publication, PartitionedSchedulesWithSamePublicationUndoBoundariesMatchTraceStateAndDraws) {
    const std::array notes{note(1, 0, 12, 60, FreshPercent{*Percent::create(50)}), drone()}; const auto before = clip(notes);
    const std::array changed{note(1, 2, 3, 60, FreshPercent{*Percent::create(50)})}; const auto after = clip(changed);
    const std::array script{0, 19, 0, 0, 19, 0, 0, 0};
    auto run = [&](int step) {
        auto p = std::make_unique<ClipPlayer>(player(before));
        std::vector<TimedEvent> sink; std::size_t used = 0;
        auto advance = [&](std::uint64_t end) {
            while (p->state().cursor.value() < end) {
                const auto begin = p->state().cursor.value();
                const auto next = std::min(end, begin + static_cast<std::uint64_t>(step));
                auto e = p->schedule(tick(begin), tick(next), std::span<const int>(script).subspan(used));
                CHECK(e.has_value()); if (!e) return;
                used += e->ticketsConsumed; append(sink, e->events);
            }
        };
        advance(8);
        auto publish = [&](const Clip& old, const Clip& replacement) {
            auto r = publishClip(*p, old, replacement, p->state().cursor); CHECK(r.has_value());
            append(sink, r->releases); p = std::make_unique<ClipPlayer>(std::move(r->player));
        };
        publish(before, after); publish(after, before); publish(before, after);
        advance(19); publish(after, before); advance(33);
        return std::tuple{sink, p->state(), used};
    };
    const auto whole = run(100);
    for (int step = 1; step <= 12; ++step) CHECK(run(step) == whole);
    LONGS_EQUAL(5, std::get<2>(whole));
}
