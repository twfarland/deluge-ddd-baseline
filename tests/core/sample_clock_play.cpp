// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec.hpp"
#include "handoff.hpp"
#include "sample_clock.hpp"
#include "performance_fixture.hpp"
#include <iostream>
#include <stdexcept>
using namespace performance_fixture;
namespace {
void require(bool condition,const char* message) { if(!condition) throw std::runtime_error(message); }
SampleFrame frame(std::uint64_t value) { return *SampleFrame::create(value); }
}
int main() {
    try {
        const auto authored=clip(std::array{note(1,0,2,60,FreshPercent{*Percent::create(50)}),drone()});
        constexpr unsigned char wire[]{
            0x44,0x43,0x4c,0x50,1,0,1,0,0,0,8,0,0,0,2,0,0,0,
            1,0,0,0,0,0,0,0,60,0,0,0,90,0,2,0,0,0,1,50,0,
            2,0,0,0,0,0,0,0,72,0,0,0,90,1,0,0,0,0,0,0,0};
        std::vector<std::byte> literal; for(auto v:wire) literal.push_back(static_cast<std::byte>(v));
        auto encoded=encodeClip(authored,{60,2}); require(encoded && *encoded==literal,"independent wire golden");
        auto decoded=decodeClip(*encoded,{60,2}); require(decoded && *decoded==authored,"complete decoded composition");
        std::optional<ClipPlayer> current{player(*decoded)}; auto direct=player(authored); const auto before=current->state();
        const std::array tickets{0,19}; const auto ticketsBefore=tickets; std::size_t consumed=0;
        const SampleClock clock{*SampleRate::create(44100),*BPM::create(137),*TicksPerQuarter::create(96),tick(0),frame(100)};
        const auto clockBefore=clock;
        auto plan=prepareBoundedPlayback(*current,tick(0),tick(16),tickets,{3,2,4}); require(plan.has_value(),"bounded prepare");
        auto proposal=adoptPreparedPlayback(*current,*plan); require(proposal.has_value(),"checked adoption");
        auto batch=plan->batch(); const auto batchBefore=batch.events;
        auto refused=mapSampleEvents(clock,batch.events,2); require(!refused && refused.error()==SampleClockError::EventLimit,"sample limit refusal");
        require(current->state()==before && current->snapshot()==authored && consumed==0 && batch.events==batchBefore && clock==clockBefore && tickets==ticketsBefore,"complete refusal preservation");
        auto mapped=mapSampleEvents(clock,batch.events,3); require(mapped.has_value(),"same-input retry");
        // Exclusive shell adoption only after the complete owned output exists.
        current.emplace(*proposal); consumed+=batch.ticketsConsumed;
        auto reference=direct.scheduleBounded(tick(0),tick(16),tickets,{3,2,4}); require(reference.has_value(),"direct reference");
        require(current->state()==direct.state() && current->snapshot()==direct.snapshot() && batch.events==reference->events && consumed==reference->ticketsConsumed && consumed==2,"complete player and ticket equivalence");
        auto off=current->stop(tick(16)), directOff=direct.stop(tick(16)); require(off && directOff && *off==*directOff,"stop equivalence");
        auto release=mapSampleEvents(clock,*off,1); require(release.has_value(),"mapped release"); mapped->insert(mapped->end(),release->begin(),release->end());
        const std::vector<TimedEvent> ticksWant{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),expected(2,EventKind::Off,1,0),expected(16,EventKind::Off,2,0,72)};
        auto trace=batch.events; append(trace,*off); require(trace==ticksWant,"literal physical trace");
        const std::vector<SampleEvent> want{
            {frame(100),EventKind::On,{activation(),*NoteId::create(1),tick(0)},*Pitch::create(60),*Velocity::create(90)},
            {frame(100),EventKind::On,{activation(),*NoteId::create(2),tick(0)},*Pitch::create(72),*Velocity::create(90)},
            {frame(502),EventKind::Off,{activation(),*NoteId::create(1),tick(0)},*Pitch::create(60),*Velocity::create(90)},
            {frame(3318),EventKind::Off,{activation(),*NoteId::create(2),tick(0)},*Pitch::create(72),*Velocity::create(90)}};
        require(*mapped==want && current->state()==direct.state() && current->snapshot()==authored && tickets==ticketsBefore && clock==clockBefore,"literal sample trace and complete final state");
        std::cout<<"CoreSampleClockPlay: independent native wire, bounded prepare/adopt, refused/retried mapping, four exact fractional sample events, complete state and two tickets\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
