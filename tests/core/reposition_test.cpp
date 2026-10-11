// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "handoff.hpp"
#include <type_traits>
#include "CppUTest/TestHarness.h"
// Checked values use explicit bool; preserve CppUTest assertions/diagnostics.
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace performance_fixture;
namespace {
MusicalPosition music(std::uint64_t n) { return *MusicalPosition::create(n); }
Condition fresh() { return FreshPercent{*Percent::create(50)}; }
constexpr SchedulingLimits ample{100,100,100};
ClipPlayer seek(const ClipPlayer& p, std::uint64_t n, std::uint64_t id=2) {
    return repositionClip(p,p.state().cursor,music(n),activation(id))->player;
}
static_assert(!std::is_convertible_v<MusicalPosition,AbsoluteTick>);
static_assert(!std::is_convertible_v<AbsoluteTick,MusicalPosition>);
}
TEST_GROUP(Reposition) {};
TEST(Reposition, CheckedDestinationAndZeroDefaults) {
    CHECK(!MusicalPosition::create(-1)); CHECK(MusicalPosition::create(UINT64_MAX));
    CHECK(MusicalPosition::create(0));
    auto p=player(clip()); CHECK(p.state().musicalOrigin==music(0));
    auto s=seek(p,12); CHECK(s.state().origin==tick(0)); CHECK(s.state().cursor==tick(0));
    CHECK(s.state().musicalOrigin==music(12)); CHECK(s.state().active);
    CHECK(s.restart(tick(0),activation(3))); CHECK(s.state().musicalOrigin==music(0));
}
TEST(Reposition, PhaseAtPhysicalZeroAndIterationWithoutChase) {
    const std::array notes{note(1,4,1,60,*Iteration::create(2,2)),note(3,2,7,65),drone()};
    auto p=player(clip(notes)); auto before=p.state(); auto r=repositionClip(p,tick(0),music(12),activation(2));
    CHECK(r); CHECK(r->releases.empty()); CHECK(p.state()==before); CHECK(p.snapshot()==clip(notes));
    CHECK(r->player.state().sounding.empty());
    const auto heads=std::vector<std::optional<AbsoluteTick>>{tick(0),tick(6),tick(4)};
    CHECK(r->player.state().nextOnsets==heads);
    auto a=r->player.schedule(tick(0),tick(5)); CHECK(a);
    const std::vector want{expected(0,EventKind::On,1,0,60,2),expected(1,EventKind::Off,1,0,60,2),expected(4,EventKind::On,2,4,72,2)};
    CHECK(*a==want); // no earlier tail or drone chase at destination
    auto b=r->player.schedule(tick(5),tick(10)); CHECK(b);
    CHECK((*b==std::vector{expected(6,EventKind::On,3,6,65,2)})); // next iteration rejects n=2 of 2
}
TEST(Reposition, ExactOverlapSustainAndCursorDueReleases) {
    const std::array notes{note(1,0,10),drone(),note(3,1,8,65)};
    auto p=player(clip(notes)); CHECK(p.schedule(tick(0),tick(9)));
    auto before=p.state(); CHECK_EQUAL(4,before.sounding.size());
    auto r=repositionClip(p,tick(9),music(12),activation(2)); CHECK(r);
    const std::vector want{expected(9,EventKind::Off,1,0),expected(9,EventKind::Off,1,8),expected(9,EventKind::Off,3,1,65),expected(9,EventKind::Off,2,0,72)};
    CHECK(r->releases==want); CHECK(p.state()==before);
    CHECK(r->player.state().sounding.empty()); CHECK(r->player.state().history==ConditionHistory{});
    auto again=repositionClip(r->player,tick(9),music(12),activation(3)); CHECK(again); CHECK(again->releases.empty());
    CHECK(again->player.state().activation==activation(3));
    CHECK(p.stop(tick(9))); auto stopped=seek(p,20); CHECK(stopped.state().active); CHECK(stopped.state().sounding.empty());
}
TEST(Reposition, PrecedenceAndInitialPhysicalOverflow) {
    const std::array notes{note(1,0,1)}; auto p=player(clip(notes),UINT64_MAX);
    auto before=p.state();
    auto a=repositionClip(p,tick(0),music(1),activation()); CHECK(!a); CHECK(a.error()==RepositionError::InvalidCursor);
    auto b=repositionClip(p,tick(UINT64_MAX),music(1),activation()); CHECK(!b); CHECK(b.error()==RepositionError::ActivationNotIncreasing);
    auto c=repositionClip(p,tick(UINT64_MAX),music(1),activation(2)); CHECK(!c); CHECK(c.error()==RepositionError::TimeOverflow);
    CHECK(p.state()==before);
}
TEST(Reposition, LogicalEndHorizonEmptyPrecedenceAndRetry) {
    auto p=seek(player(clip()),UINT64_MAX); auto before=p.state();
    CHECK(p.schedule(tick(0),tick(0))); auto a=p.schedule(tick(0),tick(1));
    CHECK(!a); CHECK(a.error()==PlaybackError::TimeOverflow); CHECK(p.state()==before);
    const std::array bad{20}; auto b=p.scheduleBounded(tick(0),tick(1),bad,ample);
    CHECK(!b); CHECK(b.error()==PlaybackError::InvalidTicket);
    auto q=seek(player(clip()),UINT64_MAX-2); CHECK(q.schedule(tick(0),tick(2)));
    CHECK(q.schedule(tick(2),tick(2))); CHECK(!q.schedule(tick(2),tick(3)));
    CHECK(q.stop(tick(2))); CHECK(q.restart(tick(2),activation(3))); CHECK(q.state().musicalOrigin==music(0));
}
TEST(Reposition, LogicalFiniteReleaseOverflowBeforeCapsIsAtomic) {
    const auto head=static_cast<std::uint32_t>((UINT64_MAX-1)%8);
    const std::array notes{note(1,head,3,60,fresh())}; auto p=seek(player(clip(notes)),UINT64_MAX-1);
    auto before=p.state(); const std::array tickets{0};
    auto a=p.scheduleBounded(tick(0),tick(1),tickets,{0,0,1}); CHECK(!a); CHECK(a.error()==PlaybackError::TimeOverflow);
    CHECK(p.state()==before); CHECK(tickets==(std::array{0}));
    auto r=repositionClip(p,tick(0),music(head),activation(3)); CHECK(r);
    CHECK(r->player.scheduleBounded(tick(0),tick(1),tickets,ample));
}
TEST(Reposition, LogicalHeadsExhaustRatherThanWrapAndPublishPreserves) {
    const std::array notes{drone()}; auto p=seek(player(clip(notes)),UINT64_MAX);
    CHECK(!p.state().nextOnsets[0]);
    auto pub=publishClip(p,p.snapshot(),p.snapshot(),tick(0)); CHECK(pub);
    CHECK(pub->player.state()==p.state()); CHECK(pub->releases.empty());
    const std::array edge{note(1,6,1)}; auto q=seek(player(clip(edge)),UINT64_MAX-1);
    CHECK(q.schedule(tick(0),tick(1))); CHECK(!q.state().nextOnsets[0]);
    CHECK(q.state().sounding[0].release==tick(1)); CHECK(q.stop(tick(1)));
}
TEST(Reposition, PartitionBoundedTicketsAndExplicitRetryEquivalent) {
    const std::array notes{note(1,4,2,60,fresh()),drone(2,fresh()),note(3,2,1,65,LatchedPercent{*Percent::create(50)})};
    const auto base=seek(player(clip(notes)),12); const std::array tickets{0,19,0,0,19,0,0,0,0,0};
    auto direct=base; auto all=direct.schedule(tick(0),tick(25),tickets); CHECK(all);
    for (std::uint64_t split=0;split<=25;++split) {
        auto p=base; auto fail=p.scheduleBounded(tick(0),tick(25),tickets,{0,0,0}); CHECK(!fail); CHECK(p.state()==base.state());
        auto a=p.scheduleBounded(tick(0),tick(split),tickets,ample); CHECK(a);
        auto b=p.scheduleBounded(tick(split),tick(25),std::span(tickets).subspan(a->ticketsConsumed),ample); CHECK(b);
        auto events=a->events; append(events,b->events); CHECK(events==all->events);
        CHECK_EQUAL(all->ticketsConsumed,a->ticketsConsumed+b->ticketsConsumed); CHECK(p.state()==direct.state());
    }
    auto p=base; auto fail=p.schedule(tick(0),tick(25),std::span<const int>{}); CHECK(!fail);
    CHECK(fail.error()==PlaybackError::InsufficientTickets); CHECK(p.state()==base.state());
    CHECK(p.schedule(tick(0),tick(25),tickets)); CHECK(p.state()==direct.state());
}
TEST(Reposition, PublicationUndoMappedIterationHistoryAndPromises) {
    const std::array notes{note(1,4,10,60,fresh()),drone()}; const auto c=clip(notes);
    auto p=seek(player(c),12); const std::array tickets{0}; CHECK(p.schedule(tick(0),tick(5),tickets));
    auto before=p.state(); const std::array changed{note(1,4,1,60,*Iteration::create(1,2)),drone(),note(3,2,1,65)};
    auto after=clip(changed); auto pub=publishClip(p,c,after,tick(5)); CHECK(pub); CHECK(pub->releases.empty());
    auto state=pub->player.state(); CHECK(state.musicalOrigin==music(12)); CHECK(state.origin==tick(0));
    CHECK(state.history==before.history); CHECK(state.sounding==before.sounding);
    CHECK((state.nextOnsets==std::vector<std::optional<AbsoluteTick>>{tick(8),std::nullopt,tick(6)}));
    auto undo=publishClip(pub->player,after,c,tick(5)); CHECK(undo); CHECK(undo->player.state()==before);
    auto b=pub->player.schedule(tick(5),tick(11)); CHECK(b);
    const std::vector want{expected(6,EventKind::On,3,6,65,2),expected(7,EventKind::Off,3,6,65,2),expected(8,EventKind::On,1,8,60,2),expected(9,EventKind::Off,1,8,60,2),expected(10,EventKind::Off,1,0,60,2)};
    CHECK(*b==want);
}
TEST(Reposition, PreparedCompleteAnchorGuardIncludingEmptyCycleDifference) {
    auto p=seek(player(clip()),12); auto empty=prepareBoundedPlayback(p,tick(0),tick(0),{},ample); CHECK(empty);
    auto q=seek(player(clip()),20); CHECK(p.state().activation==q.state().activation);
    CHECK(p.state().origin==q.state().origin); CHECK(p.state().cursor==q.state().cursor);
    auto stale=adoptPreparedPlayback(q,*empty); CHECK(!stale); CHECK(stale.error()==AdoptionError::StaleRuntime);
    auto r=seek(p,12,3); CHECK(!adoptPreparedPlayback(r,*empty));
    CHECK(adoptPreparedPlayback(p,*empty));
    const std::array notes{note(1,4,1,60,fresh())}; auto s=seek(player(clip(notes)),12); const std::array tickets{0};
    auto plan=prepareBoundedPlayback(s,tick(0),tick(2),tickets,ample); CHECK(plan);
    auto adopted=adoptPreparedPlayback(s,*plan); CHECK(adopted); auto direct=s;
    CHECK(direct.scheduleBounded(tick(0),tick(2),tickets,ample)); CHECK(adopted->state()==direct.state());
}
TEST(Reposition, ZeroDestinationEqualsFreshActivationAndStoppedGuards) {
    const auto c=clip(std::array{note(1,0,2),drone()}); auto p=player(c);
    CHECK(p.schedule(tick(0),tick(3))); auto before=p.state();
    auto r=repositionClip(p,tick(3),music(0),activation(2)); CHECK(r);
    auto freshPlayer=player(c,3,2); CHECK(r->player.state()==freshPlayer.state());
    CHECK(p.state()==before); CHECK(p.stop(tick(3))); auto stopped=p.state();
    auto wrong=repositionClip(p,tick(2),music(UINT64_MAX),activation());
    CHECK(!wrong); CHECK(wrong.error()==RepositionError::InvalidCursor);
    auto old=repositionClip(p,tick(3),music(UINT64_MAX),activation());
    CHECK(!old); CHECK(old.error()==RepositionError::ActivationNotIncreasing);
    auto active=repositionClip(p,tick(3),music(0),activation(2)); CHECK(active);
    CHECK(active->releases.empty()); CHECK(active->player.state()==freshPlayer.state()); CHECK(p.state()==stopped);
}
TEST(Reposition, EntrySoundingAndEmptyPrecedenceAtLogicalHorizon) {
    auto p=seek(player(clip(std::array{drone()})),UINT64_MAX-7);
    CHECK(p.schedule(tick(0),tick(7))); auto before=p.state();
    auto empty=p.scheduleBounded(tick(7),tick(7),{},{0,0,0}); CHECK(!empty);
    CHECK(empty.error()==PlaybackError::SoundingLimit);
    auto nonempty=p.scheduleBounded(tick(7),tick(8),{},{0,0,0}); CHECK(!nonempty);
    CHECK(nonempty.error()==PlaybackError::SoundingLimit);
    const std::array bad{20}; auto invalid=p.scheduleBounded(tick(7),tick(8),bad,{0,0,0}); CHECK(!invalid);
    CHECK(invalid.error()==PlaybackError::InvalidTicket);
    CHECK(p.scheduleBounded(tick(7),tick(7),{},{0,1,0}));
    auto overflow=p.scheduleBounded(tick(7),tick(8),{},{0,1,0}); CHECK(!overflow);
    CHECK(overflow.error()==PlaybackError::TimeOverflow); CHECK(p.state()==before);
    auto releases=p.stop(tick(7)); CHECK(releases); CHECK_EQUAL(1,releases->size());
}
TEST(Reposition, PublicationInitialPhysicalOverflowPreservesRetainedSustain) {
    const auto c=clip(std::array{drone()});
    auto p=seek(player(c,UINT64_MAX-3),8);
    CHECK(p.schedule(tick(UINT64_MAX-3),tick(UINT64_MAX-2)));
    const auto before=p.state(); const auto after=clip(std::array{drone(),note(3,4,1,65)});
    auto pub=publishClip(p,c,after,tick(UINT64_MAX-2)); CHECK(!pub);
    CHECK(pub.error()==PublicationError::TimeOverflow); CHECK(p.state()==before); CHECK(p.snapshot()==c);
}
TEST(Reposition, OwnedProposalOutlivesAllInputs) {
    auto owned=[] { const std::array notes{drone()}; auto p=player(clip(notes));
        auto a=p.schedule(tick(0),tick(1)); return *repositionClip(p,tick(1),music(16),activation(2)); }();
    CHECK_EQUAL(1,owned.releases.size()); CHECK(owned.player.snapshot()==clip(std::array{drone()}));
    CHECK(owned.player.schedule(tick(1),tick(2))); CHECK_EQUAL(1,owned.player.state().sounding.size());
}
