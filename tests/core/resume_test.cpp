// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "handoff.hpp"
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(c) CHECK_TRUE(c)
using namespace performance_fixture;
namespace {
MusicalPosition pos(std::uint64_t n) { return *MusicalPosition::create(n); }
auto resume(const ClipPlayer& p, std::uint64_t d, ResumeLimits l={100,100,100}) {
    return resumeClip(p,p.state().cursor,pos(d),activation(p.state().activation.value()+1),l);
}
}
TEST_GROUP(Resume) {};
TEST(Resume, BoundariesStoppedRepeatedAndOwned) {
    auto p=player(clip(std::array{note(1,2,4)})); const auto before=p.state();
    for (auto d : {0u,2u,6u,10u}) { auto r=resume(p,d); CHECK(r); CHECK(r->events.empty()); }
    for (auto d : {3u,5u,11u}) { auto r=resume(p,d); CHECK(r); CHECK_EQUAL(1,r->events.size()); CHECK(r->events[0].identity.musicalOccurrence==pos(d<8?2:10)); }
    CHECK(p.state()==before); CHECK(p.stop(tick(0))); auto r=resume(p,3); CHECK(r); auto again=resume(r->player,3); CHECK(again); CHECK_EQUAL(2,again->events.size()); CHECK(again->events[0].kind==EventKind::Off); CHECK(again->events[0].identity==r->events[0].identity);
}
TEST(Resume, OverlappingUniqueDeadlinesAndPairing) {
    auto p=player(clip(std::array{note(1,0,20),drone()})); CHECK(p.schedule(tick(0),tick(2)));
    auto r=resume(p,12,{5,3,3}); CHECK(r); CHECK_EQUAL(5,r->events.size());
    CHECK(r->events[0]==expected(2,EventKind::Off,1,0)); CHECK(r->events[1]==expected(2,EventKind::Off,2,0,72));
    const auto s=r->player.state(); CHECK(s.history==ConditionHistory{}); CHECK(s.musicalOrigin==pos(12)); CHECK(s.nextOnsets[0]==tick(6)); CHECK(!s.nextOnsets[1]);
    CHECK(s.sounding[0].identity.musicalOccurrence==pos(0)); CHECK(s.sounding[1].identity.musicalOccurrence==pos(8)); CHECK(s.sounding[2].identity.musicalOccurrence==pos(0));
    CHECK(s.sounding[0].release==tick(10)); CHECK(s.sounding[1].release==tick(18)); CHECK(!s.sounding[2].release);
    auto future=r->player.schedule(tick(2),tick(19)); CHECK(future);
    for (const auto& voice:s.sounding) if(voice.release) { bool found=false; for(const auto& e:*future) if(e.kind==EventKind::Off && e.identity==voice.identity) { CHECK(e.tick==*voice.release); found=true; } CHECK(found); }
    CHECK(p.state().activation==activation());
}
TEST(Resume, DirectHugeDestinationAndCaps) {
    auto p=player(clip(std::array{note(1,0,20),drone()}));
    auto r=resume(p,UINT64_MAX-100,{4,4,4}); CHECK(r); CHECK(r->events.size()<=4);
    for(auto l: {ResumeLimits{0,0,0},ResumeLimits{3,3,0}}) CHECK(resume(p,12,l).error()==ResumeError::OccurrenceLimit);
    CHECK(resume(p,12,{0,0,3}).error()==ResumeError::EventLimit);
    CHECK(resume(p,12,{3,0,3}).error()==ResumeError::SoundingLimit);
    CHECK(resume(p,12,{2,3,3}).error()==ResumeError::EventLimit);
    CHECK(resume(p,12,{3,2,3}).error()==ResumeError::SoundingLimit);
    CHECK(resume(p,12,{3,3,2}).error()==ResumeError::OccurrenceLimit);
    CHECK(resume(p,12,{3,3,3})); CHECK(resume(p,0,{0,0,0}));
}
TEST(Resume, ConditionalCandidateAndFutureTickets) {
    auto p=player(clip(std::array{note(1,2,4,60,FreshPercent{*Percent::create(50)})}));
    CHECK(resume(p,3,{0,0,0}).error()==ResumeError::OccurrenceLimit);
    CHECK(resume(p,3).error()==ResumeError::UnsupportedCondition);
    auto r=resume(p,2); CHECK(r); CHECK(r->events.empty()); const std::array script{0};
    auto b=r->player.schedule(tick(0),tick(1),script); CHECK(b); CHECK_EQUAL(1,b->ticketsConsumed); CHECK(!b->events[0].identity.musicalOccurrence);
    auto dronePlayer=player(clip(std::array{drone(2,FreshPercent{*Percent::create(50)})})); CHECK(resume(dronePlayer,8).error()==ResumeError::UnsupportedCondition);
}
TEST(Resume, OverflowAndValidationPrecedenceAtomic) {
    auto p=player(clip(std::array{note(1,0,20)})); CHECK(p.schedule(tick(0),tick(1))); const auto before=p.state();
    CHECK(resumeClip(p,tick(0),pos(12),activation(),{0,0,0}).error()==ResumeError::InvalidCursor);
    CHECK(resumeClip(p,tick(1),pos(12),activation(),{0,0,0}).error()==ResumeError::ActivationNotIncreasing);
    CHECK(resume(p,UINT64_MAX,{0,0,0}).error()==ResumeError::EventLimit);
    CHECK(resume(p,UINT64_MAX).error()==ResumeError::TimeOverflow); CHECK(p.state()==before);
    auto near=player(clip(std::array{note(1,0,20)}),UINT64_MAX-3); CHECK(resume(near,7).error()==ResumeError::TimeOverflow);
}
TEST(Resume, PartitionsBoundedPreparedAndPublication) {
    const auto c=clip(std::array{note(1,0,20),drone()}); auto initial=resume(player(c),12); CHECK(initial);
    auto whole=initial->player; auto trace=whole.schedule(tick(0),tick(25)); CHECK(trace);
    for(unsigned split=0;split<=25;++split) {
        auto p=initial->player; auto a=p.scheduleBounded(tick(0),tick(split),{},{100,100,100}); CHECK(a);
        auto plan=prepareBoundedPlayback(p,tick(split),tick(25),{},{100,100,100}); CHECK(plan);
        auto adopted=adoptPreparedPlayback(p,*plan); CHECK(adopted); auto b=plan->batch(); append(a->events,b.events);
        CHECK(a->events==*trace); CHECK(adopted->state()==whole.state());
    }
    const auto changed=clip(std::array{note(1,0,1),drone()}); auto pub=publishClip(initial->player,c,changed,tick(0)); CHECK(pub); CHECK(pub->releases.empty()); CHECK(pub->player.state().sounding==initial->player.state().sounding);
    const auto empty=clip(); auto removed=publishClip(initial->player,c,empty,tick(0)); CHECK(removed); CHECK_EQUAL(3,removed->releases.size());
    for(std::size_t i=0;i<3;++i) CHECK(removed->releases[i].identity==initial->events[i].identity);
    auto p=initial->player; auto offs=p.restart(tick(0),activation(3)); CHECK(offs); CHECK_EQUAL(3,offs->size()); for(std::size_t i=0;i<3;++i) CHECK((*offs)[i].identity==initial->events[i].identity);
    auto head=repositionClip(initial->player,tick(0),pos(12),activation(3)); CHECK(head); CHECK(head->player.state().sounding.empty()); CHECK_EQUAL(3,head->releases.size());
}
TEST(Resume, OwnedLifetimeOrderingAndReleaseBeforeNaturalHead) {
    auto owned=[] {
        const auto c=clip(std::array{note(9,1,20,70),note(4,2,14,60),note(3,0,16,60)});
        auto p=player(c); const auto before=p.state(); const auto snapshot=p.snapshot();
        auto r=resume(p,12); CHECK(r); CHECK(p.state()==before); CHECK(p.snapshot()==snapshot);
        return *r;
    }(); // proposal owns snapshot, promises and output after all inputs die
    const auto state=owned.player.state(); CHECK_EQUAL(6,owned.events.size());
    const std::array<unsigned,6> ids{3,3,4,4,9,9};
    const std::array<std::uint64_t,6> heads{0,8,2,10,1,9};
    for(std::size_t i=0;i<ids.size();++i) {
        auto e=expected(0,EventKind::On,ids[i],0,ids[i]==9?70:60,2);
        e.identity.musicalOccurrence=pos(heads[i]); CHECK(owned.events[i]==e);
        CHECK(state.sounding[i].identity==e.identity);
    }
    auto future=owned.player.scheduleBounded(tick(0),tick(5),{},{10,10,10}); CHECK(future);
    // Gate ending at musical 16 releases at physical 4 before head at musical 16.
    CHECK(future->events[0].kind==EventKind::Off); CHECK(future->events[0].tick==tick(4));
    CHECK(future->events[0].identity==owned.events[0].identity);
    CHECK(future->events[1].kind==EventKind::Off); CHECK(future->events[1].identity==owned.events[2].identity);
    CHECK(future->events[2]==expected(4,EventKind::On,3,4,60,2));
    auto offs=owned.player.stop(tick(5)); CHECK(offs); CHECK(owned.player.stop(tick(5))->empty());
    CHECK(!owned.player.state().active); CHECK(owned.player.state().sounding.empty());
}
TEST(Resume, MaximumGateIsIncrementallyBoundedAndLateConditionalIsAtomic) {
    auto p=player(clip(std::array{note(1,0,UINT32_MAX)})); const auto before=p.state();
    CHECK(resume(p,UINT64_MAX- UINT32_MAX,{100,100,1}).error()==ResumeError::OccurrenceLimit);
    CHECK(p.state()==before);
    auto mixed=player(clip(std::array{note(1,0,20),note(2,1,20,70,FreshPercent{*Percent::create(50)})}));
    const auto mixedBefore=mixed.state(); const auto authored=mixed.snapshot();
    CHECK(resume(mixed,12,{10,10,2}).error()==ResumeError::OccurrenceLimit);
    CHECK(resume(mixed,12,{2,2,3}).error()==ResumeError::UnsupportedCondition);
    CHECK(mixed.state()==mixedBefore); CHECK(mixed.snapshot()==authored);
    // No old ownership; mapped physical head overflow precedes candidate caps.
    auto near=player(clip(std::array{note(1,1,2)}),UINT64_MAX-1);
    CHECK(near.schedule(tick(UINT64_MAX-1),tick(UINT64_MAX)));
    CHECK(resume(near,0,{0,0,0}).error()==ResumeError::TimeOverflow);
}
TEST(Resume, PreparedRuntimeGuardDistinguishesLegalOccurrenceMetadata) {
    const auto c=clip(std::array{note(1,0,20)}); const auto shifted=clip(std::array{note(1,1,19)});
    auto a=resume(player(c),12); auto b=resume(player(shifted),12); CHECK(a); CHECK(b);
    auto normalized=publishClip(b->player,shifted,c,tick(0)); CHECK(normalized);
    auto sa=a->player.state(); auto sb=normalized->player.state();
    CHECK(a->player.snapshot()==normalized->player.snapshot());
    CHECK(sa.sounding[0].release==sb.sounding[0].release); CHECK(sa.sounding[1].release==sb.sounding[1].release);
    for(std::size_t i=0;i<sa.sounding.size();++i) sb.sounding[i].identity.musicalOccurrence=sa.sounding[i].identity.musicalOccurrence;
    CHECK(sa==sb); // The only runtime differences are legal occurrence tags.
    auto plan=prepareBoundedPlayback(a->player,tick(0),tick(0),{},{10,10,10}); CHECK(plan);
    CHECK(!adoptPreparedPlayback(normalized->player,*plan));
}
