// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec.hpp"
#include "editing.hpp"
#include "handoff.hpp"
#include "render_fixture.hpp"
#include <memory>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace render_fixture;
namespace { void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); } }
int main() {
    try {
        const auto authored=clip(std::array{note(1,0,2,60,FreshPercent{*Percent::create(50)}),drone()});
        constexpr unsigned char wire[]{
            0x44,0x43,0x4c,0x50,1,0,1,0,0,0,8,0,0,0,2,0,0,0,
            1,0,0,0,0,0,0,0,60,0,0,0,90,0,2,0,0,0,1,50,0,
            2,0,0,0,0,0,0,0,72,0,0,0,90,1,0,0,0,0,0,0,0};
        std::vector<std::byte> golden; for(auto x:wire) golden.push_back(static_cast<std::byte>(x));
        auto encoded=encodeClip(authored,{60,2}); require(encoded && *encoded==golden,"independent native wire");
        auto decoded=decodeClip(*encoded,{60,2}); require(decoded && *decoded==authored,"decode complete composition");
        const std::array<NoteEdit,1> edits{EnterNote{note(3,4,1,69)}};
        auto history=editNotes(*decoded,decoded->id(),edits); require(history.has_value(),"actual composition edit");
        const auto& composition=history->after();
        auto current=std::make_unique<ClipPlayer>(player(composition)); const auto beforePlayer=*current;
        const std::array tickets{0}; const auto beforeTickets=tickets;
        auto plan=prepareBoundedPlayback(*current,tick(0),tick(8),tickets,{5,2,4}); require(plan.has_value(),"actual bounded preparation");
        auto adopted=adoptPreparedPlayback(*current,*plan); require(adopted.has_value(),"checked performance adoption");
        auto nextPlayer=std::make_unique<ClipPlayer>(*adopted);
        auto stopped=nextPlayer->stop(tick(8)); require(stopped.has_value(),"actual performance stop");
        auto physical=plan->batch().events; append(physical,*stopped); const auto physicalBefore=physical;
        const std::vector expectedTicks{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),expected(2,EventKind::Off,1,0),expected(4,EventKind::On,3,4,69),expected(5,EventKind::Off,3,4,69),expected(8,EventKind::Off,2,0,72)};
        require(physical==expectedTicks,"complete independent physical identity trace");
        const SampleClock clock{*SampleRate::create(44100),*BPM::create(137),*TicksPerQuarter::create(96),tick(0),frame(100)}; const auto clockBefore=clock;
        auto mapped=mapSampleEvents(clock,physical,6); require(mapped.has_value(),"fractional sample mapping"); const auto eventsBefore=*mapped;
        const unsigned frames[]{100,100,502,904,1105,1709};
        for(unsigned i=0;i<6;++i) require((*mapped)[i]==SampleEvent{frame(frames[i]),expectedTicks[i].kind,expectedTicks[i].identity,expectedTicks[i].pitch,expectedTicks[i].velocity},"independent sample frame and full DTO golden");
        const auto p=patch(2,2,500,3,800); const auto pBefore=p;
        auto audio=std::make_unique<Renderer>(renderer(p,100,44100)); const auto beforeAudio=*audio;
        auto guard=[&] { return *audio==beforeAudio && current->state()==beforePlayer.state() && current->snapshot()==beforePlayer.snapshot() && tickets==beforeTickets && physical==physicalBefore && *mapped==eventsBefore && clock==clockBefore && p==pBefore; };
        for(const auto limits:std::array{RenderLimits{1618,2,6},RenderLimits{1619,1,6},RenderLimits{1619,2,5}}) {
            auto refused=render(*audio,1719,*mapped,limits); require(!refused,"small capacity refused");
            const auto want=limits.frames<1619?RenderError::FrameLimit:(limits.voices<2?RenderError::VoiceLimit:RenderError::EventLimit);
            require(refused.error()==want && guard(),"complete refusal state preservation");
        }
        auto whole=render(*audio,1719,*mapped,{1619,2,6}); require(whole.has_value() && guard(),"owned functional render/retry");
        double energy=0; for(auto x:whole->mono) { require(std::isfinite(x) && x>=-1 && x<=1,"finite bounded PCM"); energy+=x*x; }
        require(energy>1 && whole->proposed.voices().empty(),"nonzero energy and all stop tails retired");
        for(unsigned i=1612;i<1619;++i) require(whole->mono[i]==0,"silence after stopped release tail");
        auto segmented=*audio; std::vector<float> pcm;
        for(const auto end:std::array{502U,904U,1105U,1709U,1719U}) {
            std::vector<SampleEvent> part; for(const auto& e:*mapped) if(e.frame.value()>=segmented.cursor().value() && e.frame.value()<end) part.push_back(e);
            auto out=render(segmented,end,part,{1619,2,6}); require(out.has_value(),"actual segmented render");
            pcm.insert(pcm.end(),out->mono.begin(),out->mono.end()); segmented=out->proposed;
        }
        require(segmented==whole->proposed && pcm.size()==whole->mono.size(),"complete segmented runtime equivalence");
        for(std::size_t i=0;i<pcm.size();++i) require(std::abs(pcm[i]-whole->mono[i])<=1e-6F,"partition PCM equivalence");
        auto nextAudio=std::make_unique<Renderer>(whole->proposed); auto ownedPCM=whole->mono;
        // All throwing work precedes these exclusive shell ownership swaps.
        static_assert(noexcept(audio.swap(nextAudio))); static_assert(noexcept(current.swap(nextPlayer)));
        audio.swap(nextAudio); current.swap(nextPlayer);
        require(audio->voices().empty() && audio->cursor()==frame(1719) && ownedPCM==pcm && tickets==beforeTickets,"owned shell adoption");
        auto direct=player(composition); auto directBatch=direct.scheduleBounded(tick(0),tick(8),tickets,{5,2,4}); require(directBatch.has_value(),"direct performance control"); auto directOff=direct.stop(tick(8));
        require(directOff && *directOff==*stopped && directBatch->events==plan->batch().events && current->state()==direct.state() && current->snapshot()==direct.snapshot() && plan->batch().ticketsConsumed==1,"complete final performance control");
        std::cout<<"CoreRenderPlay: native wire/decode/edit -> bounded prepare/adopt -> six exact fractional sample events -> owned sine PCM; three atomic refusals, segmented equivalence and stop-tail silence\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
