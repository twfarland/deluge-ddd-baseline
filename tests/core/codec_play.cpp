// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec.hpp"
#include "editing.hpp"
#include "handoff.hpp"
#include "performance_fixture.hpp"
#include <memory>
#include <iostream>
using namespace performance_fixture;
namespace {
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
}
int main() {
    try {
        constexpr CodecLimits cap{60,2};
        // History and original source are destroyed before decoded ownership is used.
        auto stored=[] {
            const auto empty=clip();
            const std::array<NoteEdit,2> edits{EnterNote{note(1,0,2,60,FreshPercent{*Percent::create(50)})},EnterNote{drone()}};
            auto history=editNotes(empty,empty.id(),edits); require(history.has_value(),"edit");
            auto undone=history->undo(history->after()); require(undone && *undone==empty,"undo");
            auto redone=history->redo(*undone); require(redone && *redone==history->after(),"redo");
            return encodeClip(*redone,{60,2});
        }();
        require(stored.has_value(),"encode");
        auto decoded=decodeClip(*stored,cap); require(decoded.has_value(),"decode");
        const auto original=clip(std::array{note(1,0,2,60,FreshPercent{*Percent::create(50)}),drone()});
        require(*decoded==original,"complete authored equality");
        auto current=std::make_unique<ClipPlayer>(player(*decoded)); auto direct=player(original);
        stored->clear(); stored->shrink_to_fit();
        const std::array tickets{0,19}; std::size_t offset=0; std::vector<TimedEvent> sink;
        const auto before=current->state(); const auto* pointer=current.get();
        auto bytes=*encodeClip(original,cap); auto corrupt=bytes; corrupt[0]=std::byte{};
        auto truncated=bytes; truncated.pop_back();
        require(!decodeClip(corrupt,cap) && !decodeClip(truncated,cap) && !decodeClip(bytes,{59,2}),"storage rejection");
        require(current.get()==pointer && current->state()==before && current->snapshot()==original && sink.empty() && offset==0 && tickets==(std::array{0,19}),"rejection shell unchanged");
        auto plan=prepareBoundedPlayback(*current,tick(0),tick(16),tickets,{3,2,4}); require(plan.has_value(),"prepare");
        auto adopted=adoptPreparedPlayback(*current,*plan); require(adopted.has_value(),"adopt");
        auto replacement=std::make_unique<ClipPlayer>(*adopted); append(sink,plan->batch().events); offset+=plan->batch().ticketsConsumed; current.swap(replacement);
        auto reference=direct.scheduleBounded(tick(0),tick(16),tickets,{3,2,4}); require(reference.has_value(),"direct playback");
        require(current->state()==direct.state() && current->snapshot()==direct.snapshot() && plan->batch().events==reference->events && offset==reference->ticketsConsumed && offset==2,"complete runtime and tickets");
        auto off=current->stop(tick(16)); auto directOff=direct.stop(tick(16)); require(off && directOff && *off==*directOff,"release equivalence"); append(sink,*off);
        const std::vector want{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),expected(2,EventKind::Off,1,0),expected(16,EventKind::Off,2,0,72)};
        require(sink==want && current->state()==direct.state() && current->snapshot()==original && tickets==(std::array{0,19}),"exact trace and complete final state");
        std::cout<<"CoreCodecPlay: native owned edit/history storage, four exact events, two tickets, bounded prepare/adopt and release equivalence\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
