// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "handoff.hpp"
#include <memory>
#include <optional>
#include <iostream>
#include <type_traits>
using namespace performance_fixture;
namespace {
// Single-owner fixed-slot shell: preflight precedes all writes; no allocation,
// callbacks, devices or throwing assignment during an offer. Not a general sink.
struct Sink {
    std::array<std::optional<TimedEvent>,10> slots{};
    std::size_t used=0,available=0;
    bool offer(std::span<const TimedEvent> events) noexcept {
        if (events.size()>available || events.size()>slots.size()-used) return false;
        for (const auto& e:events) slots[used++]=e;
        available-=events.size(); return true;
    }
    bool operator==(const Sink&) const=default;
};
static_assert(std::is_nothrow_assignable_v<std::optional<TimedEvent>&,const TimedEvent&>);
static_assert(noexcept(std::declval<std::unique_ptr<ClipPlayer>&>().swap(std::declval<std::unique_ptr<ClipPlayer>&>())));
void require(bool ok,const char* msg) { if (!ok) throw std::runtime_error(msg); }
}
int main() {
    try {
        const auto c=clip(std::array{note(1,0,10,60,FreshPercent{*Percent::create(50)}),drone(),note(3,4,1,65,*Iteration::create(2,2))});
        const std::array script{0,19,0}; std::size_t offset=0; Sink sink;
        auto current=std::make_unique<ClipPlayer>(player(c));
        auto initial=prepareBoundedPlayback(*current,tick(0),tick(2),script,{2,2,1}); require(initial.has_value(),"initial prepare");
        auto initialChecked=adoptPreparedPlayback(*current,*initial); require(initialChecked.has_value(),"initial validate");
        auto initialOwner=std::make_unique<ClipPlayer>(*initialChecked); auto batch=initial->batch();
        sink.available=2; require(sink.offer(batch.events),"initial offer"); current.swap(initialOwner); offset+=batch.ticketsConsumed;
        require(offset==1,"old probabilistic ticket");
        const auto before=current->state(); const auto* oldOwner=current.get();
        auto proposal=repositionClip(*current,tick(2),*MusicalPosition::create(12),activation(2)); require(proposal.has_value(),"reposition");
        auto replacement=std::make_unique<ClipPlayer>(proposal->player); auto releases=proposal->releases;
        sink.available=1; const auto beforeSink=sink;
        require(!sink.offer(releases),"deliberate refusal");
        require(sink==beforeSink && current.get()==oldOwner && current->state()==before && current->snapshot()==c && offset==1 && script==(std::array{0,19,0}),"atomic refusal changed inputs");
        // Same owned proposal, fully materialized, accepted before noexcept swap.
        sink.available=2; require(sink.offer(releases),"release retry"); current.swap(replacement);
        PlaybackState fresh{activation(2),tick(2),tick(2),true,{tick(6),tick(6),tick(2)},{},{},*MusicalPosition::create(12)};
        require(current->state()==fresh && current->snapshot()==c && offset==1,"fresh mapped state");
        auto plan=prepareBoundedPlayback(*current,tick(2),tick(15),std::span(script).subspan(offset),{4,2,5}); require(plan.has_value(),"mapped bounded prepare");
        auto checked=adoptPreparedPlayback(*current,*plan); require(checked.has_value(),"mapped validate");
        auto next=std::make_unique<ClipPlayer>(*checked); auto output=plan->batch();
        sink.available=4; require(sink.offer(output.events),"mapped offer"); current.swap(next); offset+=output.ticketsConsumed;
        ConditionHistory history{}; history[9]=HistoryOutcome{true,tick(14)};
        PlaybackState running{activation(2),tick(2),tick(15),true,{tick(22),std::nullopt,tick(18)},
            {{{activation(2),*NoteId::create(1),tick(14)},*Pitch::create(60),*Velocity::create(90),tick(24)},
             {{activation(2),*NoteId::create(2),tick(6)},*Pitch::create(72),*Velocity::create(90),std::nullopt}},history,*MusicalPosition::create(12)};
        require(current->state()==running && current->snapshot()==c && offset==3,"complete running state/history");
        auto stopped=std::make_unique<ClipPlayer>(*current); auto offs=stopped->stop(tick(15)); require(offs.has_value(),"stop materialize");
        sink.available=2; require(sink.offer(*offs),"stop offer"); current.swap(stopped);
        const std::array want{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),
            expected(2,EventKind::Off,1,0),expected(2,EventKind::Off,2,0,72),
            expected(2,EventKind::On,3,2,65,2),expected(3,EventKind::Off,3,2,65,2),
            expected(6,EventKind::On,2,6,72,2),expected(14,EventKind::On,1,14,60,2),
            expected(15,EventKind::Off,1,14,60,2),expected(15,EventKind::Off,2,6,72,2)};
        require(sink.used==want.size(),"trace length");
        for (std::size_t i=0;i<want.size();++i) require(sink.slots[i]==want[i],"exact identity/pitch/velocity trace");
        running.active=false; running.sounding.clear(); running.history={}; for(auto& h:running.nextOnsets) h.reset();
        require(current->state()==running && current->snapshot()==c && offset==3 && script==(std::array{0,19,0}),"complete stopped state");
        std::cout<<"CoreRepositionPlay: atomic release refusal/retry, ten exact events, three tickets, complete mapped/stopped states\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
