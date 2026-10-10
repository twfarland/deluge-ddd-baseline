// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "editing.hpp"
#include <type_traits>
#include "CppUTest/TestHarness.h"
using namespace performance_fixture;
namespace {
template <typename T> void fails(const T& value, PlaybackError error) {
    CHECK_FALSE(value.has_value());
    if (!value) LONGS_EQUAL(static_cast<int>(error), static_cast<int>(value.error()));
}
static_assert(!std::is_default_constructible_v<AbsoluteTick>);
static_assert(!std::is_convertible_v<std::uint64_t, AbsoluteTick>);
static_assert(!std::is_same_v<TickPosition, AbsoluteTick>);
static_assert(!std::is_default_constructible_v<ClipPlayer>);
}
TEST_GROUP(Performance) {};
TEST(Performance, InitialOnsetsHalfOpenReleaseBeforeReplacementAndOwnedSnapshot) {
    const std::array notes{drone(), note(1, 0, 8)};
    auto p = player(clip(notes), 100);
    const auto initial = p.state();
    auto empty = p.schedule(tick(100), tick(100));
    CHECK(empty.has_value()); CHECK(empty->empty()); CHECK(p.state() == initial);
    auto a = p.schedule(tick(100), tick(108)); CHECK(a.has_value());
    const std::vector wantA{expected(100, EventKind::On, 1, 100), expected(100, EventKind::On, 2, 100, 72)};
    CHECK(*a == wantA); LONGS_EQUAL(2, p.state().sounding.size());
    auto b = p.schedule(tick(108), tick(109)); CHECK(b.has_value());
    const std::vector wantB{expected(108, EventKind::Off, 1, 100), expected(108, EventKind::On, 1, 108)};
    CHECK(*b == wantB); CHECK(*a == wantA); CHECK(initial.sounding.empty());
}
TEST(Performance, AdjacentPartitionsAtEveryBoundaryEqualWholeTraceAndFinalState) {
    // Multiple-loop gates and same-pitch overlap; reversed authored order.
    const std::array notes{note(4, 7, 17, 61), drone(3), note(2, 3, 6), note(1, 0, 19)};
    const auto c = clip(notes);
    auto whole = player(c, 41);
    const auto trace = whole.schedule(tick(41), tick(90)); CHECK(trace.has_value());
    for (std::uint64_t split = 41; split <= 90; ++split) {
        auto p = player(c, 41); std::vector<TimedEvent> sink;
        auto a = p.schedule(tick(41), tick(split)); CHECK(a.has_value()); append(sink, *a);
        auto b = p.schedule(tick(split), tick(90)); CHECK(b.has_value()); append(sink, *b);
        CHECK(sink == *trace); CHECK(p.state() == whole.state());
    }
    auto p = player(c, 41); std::vector<TimedEvent> sink;
    for (std::uint64_t t = 41; t < 90; ++t) {
        auto e = p.schedule(tick(t), tick(t)); CHECK(e.has_value()); CHECK(e->empty());
        auto r = p.schedule(tick(t), tick(t + 1)); CHECK(r.has_value()); append(sink, *r);
    }
    CHECK(sink == *trace); CHECK(p.state() == whole.state());
}
TEST(Performance, MultiLoopGatesHaveDistinctOwnershipAndExactlyOneMatchingOff) {
    const std::array notes{note(1, 0, 19)}; auto p = player(clip(notes));
    auto r = p.schedule(tick(0), tick(25)); CHECK(r.has_value());
    const std::vector want{
        expected(0, EventKind::On, 1, 0), expected(8, EventKind::On, 1, 8),
        expected(16, EventKind::On, 1, 16), expected(19, EventKind::Off, 1, 0),
        expected(24, EventKind::On, 1, 24)};
    CHECK(*r == want); LONGS_EQUAL(3, p.state().sounding.size());
    auto off = p.stop(tick(25)); CHECK(off.has_value());
    const std::vector wantOff{expected(25, EventKind::Off, 1, 8), expected(25, EventKind::Off, 1, 16), expected(25, EventKind::Off, 1, 24)};
    CHECK(*off == wantOff);
    append(*r, *off);
    for (const auto& on : *r) if (on.kind == EventKind::On) {
        int matches = 0;
        for (const auto& candidate : *r) if (candidate.kind == EventKind::Off && candidate.identity == on.identity) ++matches;
        LONGS_EQUAL(1, matches);
    }
}
TEST(Performance, DronesStartOnceAcrossHugeForwardWindowAndStopExactlyOnce) {
    const std::array notes{drone()}; auto p = player(clip(notes));
    auto r = p.schedule(tick(0), tick(UINT64_MAX)); CHECK(r.has_value());
    const std::vector want{expected(0, EventKind::On, 2, 0, 72)}; CHECK(*r == want);
    auto off = p.stop(tick(UINT64_MAX)); CHECK(off.has_value());
    const std::vector wantOff{expected(UINT64_MAX, EventKind::Off, 2, 0, 72)}; CHECK(*off == wantOff);
    auto again = p.stop(tick(UINT64_MAX)); CHECK(again.has_value()); CHECK(again->empty());
    CHECK(p.state().sounding.empty()); CHECK_FALSE(p.state().active);
    fails(p.schedule(tick(UINT64_MAX), tick(UINT64_MAX)), PlaybackError::Stopped);
}
TEST(Performance, InvalidStaleBackwardSkippedWindowsAndCommandsDoNotMutate) {
    const std::array notes{note(1, 0, 12), drone()}; auto p = player(clip(notes), 20);
    CHECK(p.schedule(tick(20), tick(23)).has_value()); const auto before = p.state();
    for (const auto& w : std::array<std::array<std::uint64_t, 2>, 5>{{{20, 23}, {24, 25}, {23, 22}, {22, 22}, {24, 24}}}) {
        fails(p.schedule(tick(w[0]), tick(w[1])), PlaybackError::InvalidWindow); CHECK(p.state() == before);
    }
    fails(p.stop(tick(24)), PlaybackError::InvalidWindow); CHECK(p.state() == before);
    fails(p.restart(tick(22), activation(2)), PlaybackError::InvalidWindow); CHECK(p.state() == before);
    fails(p.restart(tick(23), activation()), PlaybackError::ActivationNotIncreasing); CHECK(p.state() == before);
    auto e = p.schedule(tick(23), tick(23)); CHECK(e.has_value()); CHECK(e->empty()); CHECK(p.state() == before);
}
TEST(Performance, StopAndRestartOwnNewIdentityReleaseBeforeNewOnset) {
    const std::array notes{drone(), note(1, 0, 20)}; auto p = player(clip(notes));
    CHECK(p.schedule(tick(0), tick(8)).has_value());
    auto releases = p.restart(tick(8), activation(2)); CHECK(releases.has_value());
    const std::vector want{expected(8, EventKind::Off, 1, 0), expected(8, EventKind::Off, 2, 0, 72)};
    CHECK(*releases == want); CHECK(p.state().sounding.empty()); CHECK(p.state().origin == tick(8));
    auto onset = p.schedule(tick(8), tick(9)); CHECK(onset.has_value());
    const std::vector wantOn{expected(8, EventKind::On, 1, 8, 60, 2), expected(8, EventKind::On, 2, 8, 72, 2)};
    CHECK(*onset == wantOn);
    CHECK(p.stop(tick(9)).has_value()); auto s = p.state();
    auto again = p.stop(tick(9)); CHECK(again.has_value()); CHECK(again->empty()); CHECK(p.state() == s);
    fails(p.schedule(tick(9), tick(10)), PlaybackError::Stopped); CHECK(p.state() == s);
    CHECK(p.restart(tick(9), activation(3)).has_value());
    auto newOn = p.schedule(tick(9), tick(10)); CHECK(newOn.has_value());
    CHECK(newOn->at(0).identity.activation == activation(3));
}
TEST(Performance, WideTimeGateOverflowRejectsWholeWindowIncludingEarlierDueEvents) {
    CHECK_FALSE(AbsoluteTick::create(-1).has_value()); CHECK_FALSE(ActivationId::create(0).has_value());
    const std::array notes{drone(), note(1, 2, 9)}; const auto c = clip(notes);
    fails(ClipPlayer::activate(c, activation(), tick(UINT64_MAX - 1)), PlaybackError::TimeOverflow);
    auto p = player(c, UINT64_MAX - 10); const auto before = p.state();
    fails(p.schedule(tick(UINT64_MAX - 10), tick(UINT64_MAX)), PlaybackError::TimeOverflow);
    CHECK(p.state() == before);
    // Narrow window before the impossible gate is still a legitimate successful advance.
    auto ok = p.schedule(tick(UINT64_MAX - 10), tick(UINT64_MAX - 8)); CHECK(ok.has_value()); LONGS_EQUAL(1, ok->size());
    const auto running = p.state();
    fails(p.schedule(tick(UINT64_MAX - 8), tick(UINT64_MAX)), PlaybackError::TimeOverflow); CHECK(p.state() == running);
    CHECK(p.stop(tick(UINT64_MAX - 8)).has_value());
}
TEST(Performance, HorizonNoWrapAndRestartOverflowIsAtomic) {
    const std::array notes{note(1, 0, 1)}; auto p = player(clip(notes), UINT64_MAX - 2);
    auto r = p.schedule(tick(UINT64_MAX - 2), tick(UINT64_MAX)); CHECK(r.has_value());
    LONGS_EQUAL(2, r->size()); CHECK(p.state().sounding.empty()); CHECK_FALSE(p.state().nextOnsets[0].has_value());
    // Restart has a representable onset at MAX, but no nonempty window can include it.
    CHECK(p.restart(tick(UINT64_MAX), activation(2)).has_value());
    CHECK(p.schedule(tick(UINT64_MAX), tick(UINT64_MAX))->empty());
    const std::array late{note(1, 1, 1), drone()}; auto q = player(clip(late), UINT64_MAX - 4);
    CHECK(q.schedule(tick(UINT64_MAX - 4), tick(UINT64_MAX)).has_value()); const auto before = q.state();
    fails(q.restart(tick(UINT64_MAX), activation(2)), PlaybackError::TimeOverflow); CHECK(q.state() == before);
}
TEST(Performance, FormerlyUnsupportedConditionsActivateForDronesAndFutureNotes) {
    const std::array<Condition, 3> conditions{FreshPercent{*Percent::create(50)}, LatchedPercent{*Percent::create(50)}, *Iteration::create(1, 2)};
    for (const auto& condition : conditions) {
        const std::array finite{drone(), note(1, 7, 1, 60, condition)}; const auto c = clip(finite); const auto copy = c;
        auto p = ClipPlayer::activate(c, activation(), tick(0)); CHECK(p.has_value()); CHECK(c == copy);
        CHECK(p->schedule(tick(0), tick(7)).has_value());
        const std::array futureTickets{0};
        auto future = p->schedule(tick(7), tick(8), futureTickets);
        CHECK(future.has_value());
        if (future) {
            const std::vector expectedFuture{expected(7, EventKind::On, 1, 7)};
            CHECK(future->events == expectedFuture);
            LONGS_EQUAL(std::holds_alternative<Iteration>(condition) ? 0 : 1, future->ticketsConsumed);
        }
        const std::array sustain{drone(1, condition)};
        auto q = ClipPlayer::activate(clip(sustain), activation(), tick(0)); CHECK(q.has_value());
        const std::array tickets{0};
        CHECK(q->schedule(tick(0), tick(1), tickets).has_value());
    }
}
TEST(Performance, DeterministicSameTickAllReleasesBeforeAllOnsetsRegardlessOfAuthoredOrder) {
    const std::array notes{note(3, 0, 8, 64), note(1, 0, 8), note(2, 0, 8, 62)};
    auto p = player(clip(notes)); CHECK(p.schedule(tick(0), tick(8)).has_value());
    auto r = p.schedule(tick(8), tick(9)); CHECK(r.has_value());
    const std::vector want{
        expected(8, EventKind::Off, 1, 0), expected(8, EventKind::Off, 2, 0, 62), expected(8, EventKind::Off, 3, 0, 64),
        expected(8, EventKind::On, 1, 8), expected(8, EventKind::On, 2, 8, 62), expected(8, EventKind::On, 3, 8, 64)};
    CHECK(*r == want);
}
TEST(Performance, DeactivateBeforeFirstOnsetAndAfterSoundingAndRepeatedStopAreExplicit) {
    const std::array notes{drone()}; auto p = player(clip(notes));
    auto off = p.deactivate(tick(0)); CHECK(off.has_value()); CHECK(off->empty());
    CHECK(p.stop(tick(0))->empty()); CHECK_FALSE(p.state().active);
    CHECK(p.restart(tick(0), activation(2))->empty());
    CHECK(p.schedule(tick(0), tick(1)).has_value());
    auto release = p.deactivate(tick(1)); CHECK(release.has_value());
    const std::vector want{expected(1, EventKind::Off, 2, 0, 72, 2)}; CHECK(*release == want);
    CHECK(p.deactivate(tick(1))->empty()); CHECK(p.stop(tick(1))->empty());
}
TEST(Performance, PlaybackOwnsAuthoredSnapshotAndRunningEditIsNotPublished) {
    const auto finite = note(1, 0, 4); const std::array notes{finite};
    // Temporary Clip and source array may disappear immediately after activation.
    auto p = player(clip(notes));
    const auto authored = clip(notes);
    const std::array<NoteEdit, 1> edits{SetLength{{finite, NotePart::Head, finite.onset()}, *TickDuration::create(2)}};
    auto edit = editNotes(authored, authored.id(), edits); CHECK(edit.has_value());
    auto r = p.schedule(tick(0), tick(5)); CHECK(r.has_value());
    const std::vector want{expected(0, EventKind::On, 1, 0), expected(4, EventKind::Off, 1, 0)}; CHECK(*r == want);
    CHECK(authored.notes()[0] == finite); CHECK(edit->after() != authored);
    auto separatelyActivated = player(edit->after());
    auto newTrace = separatelyActivated.schedule(tick(0), tick(5)); CHECK(newTrace.has_value());
    CHECK(newTrace->at(1).tick == tick(2));
}
TEST(Performance, EmptyClipAndFiniteCrossBoundaryStopAtPendingReleaseTick) {
    auto empty = player(clip()); auto r = empty.schedule(tick(0), tick(UINT64_MAX));
    CHECK(r.has_value()); CHECK(r->empty()); CHECK(empty.stop(tick(UINT64_MAX))->empty());
    const std::array notes{note(1, 6, 5)}; auto p = player(clip(notes));
    auto a = p.schedule(tick(0), tick(11)); CHECK(a.has_value()); LONGS_EQUAL(1, a->size());
    auto stop = p.stop(tick(11)); CHECK(stop.has_value());
    const std::vector want{expected(11, EventKind::Off, 1, 6)}; CHECK(*stop == want);
    CHECK(p.stop(tick(11))->empty());
}
