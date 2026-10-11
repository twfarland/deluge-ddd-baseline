// SPDX-License-Identifier: GPL-3.0-or-later
#include "handoff.hpp"
#include "performance_fixture.hpp"
#include <memory>
#include <type_traits>
#include <utility>
#include "CppUTest/TestHarness.h"
using namespace performance_fixture;
namespace {
Condition fresh(int p) { return FreshPercent{*Percent::create(p)}; }
constexpr SchedulingLimits ample{100,20,100};
static_assert(!std::is_default_constructible_v<PreparedPlayback>);
static_assert(!std::is_copy_assignable_v<PreparedPlayback>);
static_assert(!std::is_move_assignable_v<PreparedPlayback>);
static_assert(std::is_copy_constructible_v<PreparedPlayback>);
static_assert(std::is_constructible_v<PreparedPlayback, PreparedPlayback&&>);
static_assert(!std::is_nothrow_constructible_v<PreparedPlayback, PreparedPlayback&&>);
static_assert(!std::is_copy_assignable_v<Clip>);
void stale(const ClipPlayer& current, const PreparedPlayback& plan, AdoptionError error) {
    const auto state=current.state(); const auto snapshot=current.snapshot();
    const auto evidence=plan.beforeState(); const auto batch=plan.batch();
    auto r=adoptPreparedPlayback(current,plan);
    CHECK_FALSE(r.has_value()); if (!r) CHECK(r.error()==error);
    CHECK(current.state()==state); CHECK(current.snapshot()==snapshot);
    CHECK(plan.beforeState()==evidence); CHECK(plan.batch().events==batch.events);
    LONGS_EQUAL(batch.ticketsConsumed,plan.ticketsConsumed());
}
void error(const ClipPlayer& p, std::uint64_t end, std::span<const int> script,
           SchedulingLimits limits, PlaybackError want) {
    const auto state=p.state(); const auto snapshot=p.snapshot();
    auto direct=p; auto d=direct.scheduleBounded(state.cursor,tick(end),script,limits);
    auto r=prepareBoundedPlayback(p,state.cursor,tick(end),script,limits);
    CHECK_FALSE(r.has_value()); CHECK_FALSE(d.has_value());
    if (!r && !d) { CHECK(r.error()==want); CHECK(r.error()==d.error()); }
    CHECK(p.state()==state); CHECK(p.snapshot()==snapshot);
}
}
TEST_GROUP(Handoff) {};
TEST(Handoff, SuccessIsOwnedImmutableAndDoesNotConsumeOrMutateInputs) {
    const std::array notes{note(1,0,12,60,fresh(50))}; const auto c=clip(notes);
    auto p=player(c); const auto before=p.state(); const std::array script{0,19};
    auto plan=prepareBoundedPlayback(p,tick(0),tick(9),script,ample);
    CHECK(plan.has_value()); CHECK(p.state()==before); CHECK(p.snapshot()==c);
    CHECK(script==(std::array{0,19})); LONGS_EQUAL(2,plan->ticketsConsumed());
    auto inspection=plan->beforeState(); inspection.nextOnsets.clear(); inspection.history={};
    auto batch=plan->batch(); batch.events.clear(); batch.ticketsConsumed=999;
    CHECK(plan->beforeState()==before); LONGS_EQUAL(1,plan->batch().events.size());
    auto adopted=adoptPreparedPlayback(p,*plan); CHECK(adopted.has_value());
    auto direct=p; auto want=direct.scheduleBounded(tick(0),tick(9),script,ample);
    CHECK(want.has_value()); CHECK(adopted->state()==direct.state());
    CHECK(plan->batch().events==want->events); CHECK(p.state()==before);
}
TEST(Handoff, LifetimeCopiesAndRvaluesRetainCoherentEvidence) {
    auto plan=[] {
        const std::array notes{note(1,0,1,60,fresh(50))};
        const std::array script{0}; auto p=player(clip(notes));
        return *prepareBoundedPlayback(p,tick(0),tick(2),script,ample);
    }();
    const auto copy=plan; const auto rvalue=std::move(plan);
    const std::array notes{note(1,0,1,60,fresh(50))}; auto p=player(clip(notes));
    for (const auto* candidate : std::array<const PreparedPlayback*,3>{&plan,&copy,&rvalue}) {
        auto r=adoptPreparedPlayback(p,*candidate); CHECK(r.has_value());
        LONGS_EQUAL(2,candidate->batch().events.size()); LONGS_EQUAL(1,candidate->ticketsConsumed());
        CHECK(candidate->beforeState()==p.state()); CHECK(r->state().cursor==tick(2));
    }
    auto proposal=adoptPreparedPlayback(p,copy); CHECK(proposal->stop(tick(2)).has_value());
    auto independent=adoptPreparedPlayback(p,rvalue); CHECK(independent->state().active);
}
TEST(Handoff, AllCapsAndShortageAfterStagedDrawsPropagateWithoutPartialPlan) {
    const std::array notes{note(1,0,12,60,fresh(50))}; auto p=player(clip(notes));
    const std::array script{0,0};
    error(p,9,script,{1,2,2},PlaybackError::EventLimit);
    error(p,9,script,{2,1,2},PlaybackError::SoundingLimit);
    error(p,9,script,{2,2,1},PlaybackError::DueTickLimit);
    error(p,9,std::array{0},ample,PlaybackError::InsufficientTickets);
    error(p,0,std::array{0,20},ample,PlaybackError::InvalidTicket);
    CHECK(script==(std::array{0,0}));
}
TEST(Handoff, OverflowAfterStagedDrawAndWindowStoppedValidation) {
    const std::array notes{note(1,0,1,60,fresh(50)),note(2,1,8,64)};
    auto p=player(clip(notes),UINT64_MAX-3);
    error(p,UINT64_MAX,std::array{0},ample,PlaybackError::TimeOverflow);
    auto invalid=prepareBoundedPlayback(p,tick(0),tick(1),{},ample);
    CHECK_FALSE(invalid.has_value()); CHECK(invalid.error()==PlaybackError::InvalidWindow);
    CHECK(p.stop(p.state().cursor).has_value());
    error(p,UINT64_MAX-3,std::array{20},ample,PlaybackError::Stopped);
}
TEST(Handoff, EmptyRepeatAndOversizedEntryNonemptyReplay) {
    const std::array notes{drone()}; auto p=player(clip(notes));
    auto empty=prepareBoundedPlayback(p,tick(0),tick(0),{},{0,0,0}); CHECK(empty.has_value());
    auto a=adoptPreparedPlayback(p,*empty); auto b=adoptPreparedPlayback(*a,*empty);
    CHECK(b.has_value()); CHECK(b->state()==p.state());
    CHECK(empty->batch().events.empty()); LONGS_EQUAL(0,empty->ticketsConsumed());
    auto plan=prepareBoundedPlayback(p,tick(0),tick(1),{},ample); CHECK(plan.has_value());
    auto next=adoptPreparedPlayback(p,*plan); CHECK(next.has_value());
    stale(*next,*plan,AdoptionError::StaleRuntime);
    error(*next,1,{},{0,0,0},PlaybackError::SoundingLimit);
}
TEST(Handoff, IdentitySnapshotRuntimePrecedenceAndLegalPhaseChanges) {
    const std::array notes{note(1,0,4)}; const auto c=clip(notes); auto p=player(c);
    auto plan=prepareBoundedPlayback(p,tick(0),tick(1),{},ample); CHECK(plan.has_value());
    const auto other=*Clip::create(*ClipId::create(2),*TickDuration::create(8),{});
    stale(player(other,5,2),*plan,AdoptionError::WrongClip);
    stale(player(clip()),*plan,AdoptionError::StaleSnapshot);
    auto resized=player(clip(notes,16)); stale(resized,*plan,AdoptionError::StaleSnapshot);
    auto activationChanged=player(c,0,2);
    CHECK(activationChanged.state().activation!=p.state().activation);
    stale(activationChanged,*plan,AdoptionError::StaleRuntime);
    auto originChanged=player(c,1); CHECK(originChanged.state().origin!=p.state().origin);
    stale(originChanged,*plan,AdoptionError::StaleRuntime);
    auto advanced=p; CHECK(advanced.schedule(tick(0),tick(1)).has_value());
    CHECK(advanced.state().cursor!=p.state().cursor);
    CHECK(advanced.state().nextOnsets!=p.state().nextOnsets);
    stale(advanced,*plan,AdoptionError::StaleRuntime);
    auto stopped=p; CHECK(stopped.stop(tick(0)).has_value()); CHECK_FALSE(stopped.state().active);
    stale(stopped,*plan,AdoptionError::StaleRuntime);
}
TEST(Handoff, SameCursorPublicationRejectsAuthoredChangeAndAcceptsSemanticABA) {
    const std::array notes{note(1,0,4)}; const auto c=clip(notes); auto p=player(c);
    auto plan=prepareBoundedPlayback(p,tick(0),tick(1),{},ample); CHECK(plan.has_value());
    auto changed=publishClip(p,c,clip(),tick(0)); CHECK(changed.has_value());
    stale(changed->player,*plan,AdoptionError::StaleSnapshot);
    auto restored=publishClip(changed->player,clip(),c,tick(0)); CHECK(restored.has_value());
    CHECK(restored->player.state()==p.state());
    CHECK(adoptPreparedPlayback(restored->player,*plan).has_value());
}
TEST(Handoff, SameSnapshotCursorPublicationDrainsPromiseAndRejectsRuntime) {
    const std::array notes{note(1,0,8)}; const auto c=clip(notes); auto p=player(c);
    CHECK(p.schedule(tick(0),tick(8)).has_value());
    auto plan=prepareBoundedPlayback(p,tick(8),tick(9),{},ample); CHECK(plan.has_value());
    auto drained=publishClip(p,c,c,tick(8)); CHECK(drained.has_value());
    CHECK(drained->player.state().cursor==p.state().cursor);
    CHECK(drained->player.snapshot()==p.snapshot());
    CHECK(drained->player.state().sounding!=p.state().sounding);
    stale(drained->player,*plan,AdoptionError::StaleRuntime);
}
TEST(Handoff, CompleteHistoryGuardIncludingSilentPriorOutcomes) {
    const std::array notes{note(1,0,1,60,fresh(50))}; const auto c=clip(notes);
    auto p=player(c), q=player(c);
    CHECK(p.schedule(tick(0),tick(2),std::array{0}).has_value());
    CHECK(q.schedule(tick(0),tick(2),std::array{19}).has_value());
    CHECK(p.state().sounding==q.state().sounding); CHECK(p.state().nextOnsets==q.state().nextOnsets);
    CHECK(p.state().history!=q.state().history);
    auto plan=prepareBoundedPlayback(p,tick(2),tick(3),{},ample); CHECK(plan.has_value());
    stale(q,*plan,AdoptionError::StaleRuntime);
}
TEST(Handoff, RetainedSoundingValuesAndDeadlinesAreCompleteGuardEvidence) {
    const std::array currentNotes{note(1,0,4)}; const auto c=clip(currentNotes);
    auto p=player(c); CHECK(p.schedule(tick(0),tick(1)).has_value());
    auto plan=prepareBoundedPlayback(p,tick(1),tick(2),{},ample); CHECK(plan.has_value());
    const auto alteredVelocity=*Note::create(*NoteId::create(1),*TickPosition::create(0),
        *Pitch::create(60),*Velocity::create(91),FiniteGate{*TickDuration::create(4)},Always{});
    for (const auto& oldNote : std::array{note(1,0,5),alteredVelocity}) {
        const std::array oldNotes{oldNote}; const auto old=clip(oldNotes); auto q=player(old);
        CHECK(q.schedule(tick(0),tick(1)).has_value());
        auto same=publishClip(q,old,c,tick(1)); CHECK(same.has_value());
        CHECK(same->player.snapshot()==p.snapshot());
        CHECK(same->player.state().nextOnsets==p.state().nextOnsets);
        CHECK(same->player.state().sounding!=p.state().sounding);
        stale(same->player,*plan,AdoptionError::StaleRuntime);
    }
}
TEST(Handoff, SoundingOnsetIdentityGuardAtEqualPhaseAndDeadline) {
    const std::array notes{note(1,0,12)}; const auto c=clip(notes); auto p=player(c);
    CHECK(p.schedule(tick(0),tick(2)).has_value());
    auto plan=prepareBoundedPlayback(p,tick(2),tick(3),{},ample); CHECK(plan.has_value());
    const std::array oldNotes{note(1,1,11)}; const auto old=clip(oldNotes); auto q=player(old);
    CHECK(q.schedule(tick(0),tick(2)).has_value());
    auto same=publishClip(q,old,c,tick(2)); CHECK(same.has_value());
    const auto x=p.state(), y=same->player.state();
    CHECK(x.cursor==y.cursor); CHECK(x.nextOnsets==y.nextOnsets); CHECK(x.history==y.history);
    CHECK(x.sounding[0].release==y.sounding[0].release);
    CHECK(x.sounding[0].identity!=y.sounding[0].identity);
    stale(same->player,*plan,AdoptionError::StaleRuntime);
}
TEST(Handoff, OwnedBatchSurvivesPlanAndProposalDestruction) {
    ScheduledBatch saved{{},0};
    {
        const std::array notes{note(1,0,1,60,fresh(50))}; auto p=player(clip(notes));
        auto plan=prepareBoundedPlayback(p,tick(0),tick(2),std::array{0},ample);
        CHECK(plan.has_value()); saved=plan->batch();
        auto proposal=adoptPreparedPlayback(p,*plan); CHECK(proposal.has_value());
        CHECK(proposal->stop(tick(2)).has_value());
    }
    const std::vector want{expected(0,EventKind::On,1,0),expected(1,EventKind::Off,1,0)};
    CHECK(saved.events==want); LONGS_EQUAL(1,saved.ticketsConsumed);
}
TEST(Handoff, PendingHeadsGuardAfterRemovalAndRestoreOfSoundingSustain) {
    const std::array notes{drone()}; const auto c=clip(notes); auto p=player(c);
    CHECK(p.schedule(tick(0),tick(1)).has_value());
    auto plan=prepareBoundedPlayback(p,tick(1),tick(2),{},ample); CHECK(plan.has_value());
    auto removed=publishClip(p,c,clip(),tick(1)); CHECK(removed.has_value());
    auto restored=publishClip(removed->player,clip(),c,tick(1)); CHECK(restored.has_value());
    CHECK(restored->player.snapshot()==c); CHECK(restored->player.state().cursor==tick(1));
    CHECK(restored->player.state().nextOnsets!=p.state().nextOnsets);
    stale(restored->player,*plan,AdoptionError::StaleRuntime);
}
TEST(Handoff, EveryPartitionMatchesBoundedAndUnboundedWithHistoryAndConsumption) {
    const std::array notes{note(1,0,9,60,fresh(30)),
        note(4,0,19,64,LatchedPercent{*Percent::create(30)}),drone(3,fresh(50)),
        note(2,2,10,62,*Iteration::create(2,3))}; const auto c=clip(notes);
    std::array<int,64> script{};
    for (std::size_t i=0;i<script.size();++i) script[i]=i%3==0?19:0;
    auto whole=player(c); auto want=whole.schedule(tick(0),tick(33),script); CHECK(want.has_value());
    for (std::uint64_t split=0;split<=33;++split) {
        auto p=std::make_unique<ClipPlayer>(player(c));
        std::vector<TimedEvent> trace; std::size_t consumed=0;
        for (auto end : std::array{split,std::uint64_t{33}}) {
            auto plan=prepareBoundedPlayback(*p,p->state().cursor,tick(end),std::span(script).subspan(consumed),ample);
            CHECK(plan.has_value()); auto direct=*p;
            auto bounded=direct.scheduleBounded(p->state().cursor,tick(end),std::span(script).subspan(consumed),ample);
            CHECK(bounded.has_value()); CHECK(plan->batch().events==bounded->events);
            auto proposal=adoptPreparedPlayback(*p,*plan); CHECK(proposal.has_value());
            CHECK(proposal->state()==direct.state()); append(trace,plan->batch().events);
            consumed+=plan->ticketsConsumed();
            // All construction precedes the nonthrowing shell ownership swap.
            auto next=std::make_unique<ClipPlayer>(*proposal); p.swap(next);
        }
        CHECK(trace==want->events); CHECK(p->state()==whole.state());
        LONGS_EQUAL(want->ticketsConsumed,consumed);
    }
}
