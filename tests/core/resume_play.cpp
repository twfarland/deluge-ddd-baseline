// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include "handoff.hpp"
#include <memory>
#include <optional>
#include <iostream>
#include <type_traits>
using namespace performance_fixture;
namespace {
struct Sink {
    std::array<std::optional<TimedEvent>,16> slots{};
    std::size_t used=0,available=0;
    bool offer(std::span<const TimedEvent> events) noexcept {
        if(events.size()>available || events.size()>slots.size()-used) return false;
        for(const auto& e:events) slots[used++]=e;
        available-=events.size(); return true;
    }
    bool operator==(const Sink&) const=default;
};
static_assert(std::is_nothrow_assignable_v<std::optional<TimedEvent>&,const TimedEvent&>);
static_assert(noexcept(std::declval<std::unique_ptr<ClipPlayer>&>().swap(std::declval<std::unique_ptr<ClipPlayer>&>())));
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
TimedEvent tagged(std::uint64_t t,EventKind k,unsigned id,unsigned pitch,std::uint64_t h) {
    auto e=expected(t,k,id,2,pitch,2); e.identity.musicalOccurrence=*MusicalPosition::create(h); return e;
}
}
int main() {
    try {
        const auto c=clip(std::array{note(1,0,20),drone()}); const std::array script{19,0}; std::size_t offset=0;
        auto current=std::make_unique<ClipPlayer>(player(c)); Sink sink;
        auto start=current->schedule(tick(0),tick(2),script); require(start.has_value(),"old playback"); sink.available=2; require(sink.offer(start->events),"old On offer");
        const auto before=current->state(); const auto* old=current.get();
        auto proposal=resumeClip(*current,tick(2),*MusicalPosition::create(12),activation(2),{5,3,3}); require(proposal.has_value(),"resume");
        auto replacement=std::make_unique<ClipPlayer>(proposal->player); auto batch=proposal->events;
        sink.available=4; const auto refused=sink; require(!sink.offer(batch),"refusal required");
        require(sink==refused && current.get()==old && current->state()==before && current->snapshot()==c && offset==0 && script==(std::array{19,0}),"refusal atomicity");
        sink.available=5; require(sink.offer(batch),"same batch retry"); current.swap(replacement);
        PlaybackState resumed{activation(2),tick(2),tick(2),true,{tick(6),std::nullopt},
            {{tagged(2,EventKind::On,1,60,0).identity,*Pitch::create(60),*Velocity::create(90),tick(10)},
             {tagged(2,EventKind::On,1,60,8).identity,*Pitch::create(60),*Velocity::create(90),tick(18)},
             {tagged(2,EventKind::On,2,72,0).identity,*Pitch::create(72),*Velocity::create(90),std::nullopt}}, {},*MusicalPosition::create(12)};
        require(current->state()==resumed,"complete resumed state");
        auto plan=prepareBoundedPlayback(*current,tick(2),tick(11),script,{2,4,2}); require(plan.has_value(),"prepared future");
        auto checked=adoptPreparedPlayback(*current,*plan); require(checked.has_value(),"checked adoption");
        auto future=std::make_unique<ClipPlayer>(*checked); auto output=plan->batch(); sink.available=2; require(sink.offer(output.events),"future offer"); current.swap(future); offset+=output.ticketsConsumed;
        resumed.cursor=tick(11); resumed.nextOnsets[0]=tick(14); resumed.sounding.erase(resumed.sounding.begin());
        resumed.sounding.insert(resumed.sounding.begin()+1,SoundingEvent{{activation(2),*NoteId::create(1),tick(6)},*Pitch::create(60),*Velocity::create(90),tick(26)});
        require(current->state()==resumed,"complete future state");
        auto stopped=std::make_unique<ClipPlayer>(*current); auto offs=stopped->stop(tick(11)); require(offs.has_value(),"stop materialization"); sink.available=3; require(sink.offer(*offs),"stop offer"); current.swap(stopped);
        const std::array want{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),
            expected(2,EventKind::Off,1,0),expected(2,EventKind::Off,2,0,72),
            tagged(2,EventKind::On,1,60,0),tagged(2,EventKind::On,1,60,8),tagged(2,EventKind::On,2,72,0),
            expected(6,EventKind::On,1,6,60,2),tagged(10,EventKind::Off,1,60,0),
            tagged(11,EventKind::Off,1,60,8),expected(11,EventKind::Off,1,6,60,2),tagged(11,EventKind::Off,2,72,0)};
        require(sink.used==want.size(),"trace size"); for(std::size_t i=0;i<want.size();++i) require(sink.slots[i]==want[i],"complete trace");
        resumed.active=false; resumed.sounding.clear(); resumed.history={}; for(auto& h:resumed.nextOnsets) h.reset();
        require(current->state()==resumed && current->snapshot()==c && offset==0 && script==(std::array{19,0}),"complete stop and script");
        std::cout<<"CoreResumePlay: 12 exact events, atomic old-Off/resumed-On refusal/retry, prepared future, complete state and zero tickets\n"; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
