// SPDX-License-Identifier: GPL-3.0-or-later
#include "render_fixture.hpp"
#include <cmath>
#include <type_traits>
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace render_fixture;
static_assert(!std::is_convertible_v<AttackFrames,DecayFrames>);
static_assert(!std::is_convertible_v<SustainMilli,MasterGainMilli>);
static_assert(!std::is_convertible_v<SampleFrame,SampleRate>);
static_assert(!std::is_convertible_v<Pitch,Velocity>);
static_assert(!std::is_constructible_v<AttackFrames,unsigned>);
static_assert(!std::is_constructible_v<Renderer,SampleRate,SinePatch,SampleFrame>);
TEST_GROUP(RenderTests) {};
TEST(RenderTests, CheckedParameters) {
    CHECK(!AttackFrames::create(-1)); CHECK(!DecayFrames::create(UINT64_MAX));
    CHECK(ReleaseFrames::create(UINT32_MAX)); CHECK(AttackFrames::create(0));
    CHECK(!SustainMilli::create(1001)); CHECK(!MasterGainMilli::create(-1));
    CHECK(SustainMilli::create(0)); CHECK(MasterGainMilli::create(1000));
    CHECK(!SampleRate::create(7999)); CHECK(Pitch::create(-1));
}
TEST(RenderTests, IndependentDiscreteGoldenAndRelease) {
    const auto r=renderer(); const auto before=r; const std::vector e{event(0),event(5,EventKind::Off)}; const auto input=e;
    auto out=render(r,9,e); CHECK(out); CHECK(r==before); CHECK(e==input);
    const double golden[]{0,.338737920245,.478067992312,.430371013502,.491143625364,.329229446865,.146051113341,0,0};
    for(unsigned i=0;i<9;++i) DOUBLES_EQUAL(golden[i],out->mono[i],1e-6);
    CHECK(out->proposed.voices().empty()); CHECK(out->proposed.cursor()==frame(9));
    auto attack=render(r,1,std::array{event(0)}); CHECK(attack);
    const auto& v=attack->proposed.voices()[0]; CHECK(v.identity==e[0].identity);
    CHECK(v.pitch==e[0].pitch); CHECK(v.velocity==e[0].velocity);
    DOUBLES_EQUAL(.055,v.phaseCycles,1e-12); DOUBLES_EQUAL(.5,v.lastLevel,1e-12);
    CHECK_EQUAL(1,v.age); CHECK(!v.releasing); CHECK_EQUAL(0,v.releaseAge); DOUBLES_EQUAL(0,v.releaseLevel,0);
    auto tail=render(out->proposed,12); CHECK(tail); for(auto x:tail->mono) DOUBLES_EQUAL(0,x,0);
}
TEST(RenderTests, ReleaseCapturesLastRenderedLevelAndCompleteTailState) {
    auto gated=render(renderer(),3,std::array{event(0)}); CHECK(gated);
    const auto before=gated->proposed; auto tail=render(before,4,std::array{event(3,EventKind::Off)}); CHECK(tail); CHECK(gated->proposed==before);
    const auto& v=tail->proposed.voices()[0]; CHECK(v.identity==event(0).identity); CHECK(v.pitch==*Pitch::create(69)); CHECK(v.velocity==*Velocity::create(127));
    CHECK(v.releasing); CHECK_EQUAL(4,v.age); CHECK_EQUAL(1,v.releaseAge);
    DOUBLES_EQUAL(.75,v.releaseLevel,0); DOUBLES_EQUAL(.5,v.lastLevel,1e-12); DOUBLES_EQUAL(.22,v.phaseCycles,1e-12); DOUBLES_EQUAL(.055,v.phaseStep,1e-12);
    DOUBLES_EQUAL(.430371013502,tail->mono[0],1e-6);
    auto middle=render(tail->proposed,5); CHECK(middle); DOUBLES_EQUAL(.25,middle->proposed.voices()[0].lastLevel,1e-12);
    auto retired=render(middle->proposed,6); CHECK(retired); CHECK(retired->proposed.voices().empty()); DOUBLES_EQUAL(0,retired->mono[0],0);
}
TEST(RenderTests, ZeroDurationsVelocityGainAndClipping) {
    const auto r=renderer(patch(0,0,1000,0,500));
    auto out=render(r,2,std::array{event(0,EventKind::On,1,69,64)}); CHECK(out);
    DOUBLES_EQUAL(.08535128699094,out->mono[1],1e-6);
    DOUBLES_EQUAL(1,out->proposed.voices()[0].lastLevel,0);
    auto off=render(out->proposed,3,std::array{event(2,EventKind::Off,1,69,64)}); CHECK(off); CHECK(off->proposed.voices().empty()); DOUBLES_EQUAL(0,off->mono[0],0);
    auto clipped=render(renderer(patch(0,0,1000,0)),12,std::array{event(0),event(0,EventKind::On,2),event(0,EventKind::On,3),event(0,EventKind::On,4)});
    CHECK(clipped); DOUBLES_EQUAL(1,clipped->mono[1],0); DOUBLES_EQUAL(-1,clipped->mono[11],0);
    for(auto x:clipped->mono) CHECK(std::isfinite(x) && x>=-1 && x<=1);
}
TEST(RenderTests, ZeroAttackOrDecayAndLargeDurationSum) {
    auto d=render(renderer(patch(0,2,500)),2,std::array{event(0)}); CHECK(d);
    auto first=render(renderer(patch(0,2,500)),1,std::array{event(0)}); CHECK(first); DOUBLES_EQUAL(.75,first->proposed.voices()[0].lastLevel,0);
    DOUBLES_EQUAL(.5,d->proposed.voices()[0].lastLevel,0);
    auto a=render(renderer(patch(2,0,250)),3,std::array{event(0)}); CHECK(a); DOUBLES_EQUAL(.25,a->proposed.voices()[0].lastLevel,0);
    auto huge=render(renderer(patch(UINT32_MAX,UINT32_MAX)),2,std::array{event(0)}); CHECK(huge);
    DOUBLES_EQUAL(2.0/4294967295.0,huge->proposed.voices()[0].lastLevel,1e-18);
}
TEST(RenderTests, SilentGatedIdentityAndPhaseRemainOwned) {
    for(const auto p:std::array{patch(0,0,0),patch(0,0,1000,3,0)}) {
        const auto r=renderer(p); auto out=render(r,5,std::array{event(0)}); CHECK(out);
        CHECK_EQUAL(1,out->proposed.voices().size()); DOUBLES_EQUAL(.275,out->proposed.voices()[0].phaseCycles,1e-12);
        for(auto x:out->mono) DOUBLES_EQUAL(0,x,0);
        auto off=render(out->proposed,8,std::array{event(5,EventKind::Off)}); CHECK(off); CHECK(off->proposed.voices().empty());
    }
    auto noPrior=render(renderer(),1,std::array{event(0),event(0,EventKind::Off)}); CHECK(noPrior); CHECK(noPrior->proposed.voices().empty());
}
TEST(RenderTests, LimitsAndValidationPrecedence) {
    const auto r=renderer(); const auto bad=event(2); const std::array e{bad};
    auto wrong=renderBlock(r,frame(1),frame(0),e,{0,0,0}); CHECK(!wrong); CHECK(wrong.error()==RenderError::InvalidWindow);
    auto frames=render(r,2,e,{1,0,0}); CHECK(!frames); CHECK(frames.error()==RenderError::FrameLimit);
    auto count=render(r,2,e,{2,0,0}); CHECK(!count); CHECK(count.error()==RenderError::EventLimit);
    auto time=render(r,2,e,{2,0,1}); CHECK(!time); CHECK(time.error()==RenderError::InvalidEvent);
    auto full=render(r,1,std::array{event(0)}); CHECK(full);
    const auto current=full->proposed; const auto before=current;
    auto entry=render(current,1,{}, {0,0,0}); CHECK(!entry); CHECK(entry.error()==RenderError::VoiceLimit);
    auto entryOff=render(current,2,std::array{event(1,EventKind::Off)},{1,0,0}); CHECK(!entryOff); CHECK(entryOff.error()==RenderError::VoiceLimit);
    CHECK(current==before);
    auto grow=render(r,2,std::array{event(0),event(1,EventKind::On,2)},{2,1,2}); CHECK(!grow); CHECK(grow.error()==RenderError::VoiceLimit);
    CHECK(r==renderer());
    auto retry=render(r,2,std::array{event(0),event(1,EventKind::On,2)},{2,2,2}); CHECK(retry);
    auto enormous=render(r,UINT64_MAX,{}, {10,0,0}); CHECK(!enormous); CHECK(enormous.error()==RenderError::FrameLimit);
    if constexpr(sizeof(std::size_t)<8) {
        auto width=render(r,UINT64_MAX,{}, {SIZE_MAX,0,0}); CHECK(!width); CHECK(width.error()==RenderError::FrameLimit);
    }
}
TEST(RenderTests, EmptyHalfOpenOrderAndSilence) {
    const auto r=renderer(); auto empty=render(r,0,{}, {0,0,0}); CHECK(empty); CHECK(empty->mono.empty()); CHECK(empty->proposed==r);
    auto nonempty=render(r,0,std::array{event(0)},{0,0,1}); CHECK(!nonempty); CHECK(nonempty.error()==RenderError::InvalidEvent);
    for(const auto e:std::array{std::vector{event(2)},std::vector{event(1),event(0)},std::vector{event(0,static_cast<EventKind>(99))}}) {
        auto out=render(r,2,e); CHECK(!out); CHECK(out.error()==RenderError::InvalidEvent);
    }
    auto origin=renderer(patch(),10); auto before=render(origin,11,std::array{event(9)}); CHECK(!before); CHECK(before.error()==RenderError::InvalidEvent);
    auto silence=render(r,1000,{}, {1000,0,0}); CHECK(silence); CHECK_EQUAL(1000,silence->mono.size()); for(auto x:silence->mono) DOUBLES_EQUAL(0,x,0);
    auto max=renderer(patch(),UINT64_MAX); auto maxEmpty=render(max,UINT64_MAX,{}, {0,0,0}); CHECK(maxEmpty); CHECK(maxEmpty->proposed==max);
    auto near=render(renderer(patch(),UINT64_MAX-1),UINT64_MAX,std::array{event(UINT64_MAX-1)}); CHECK(near); CHECK_EQUAL(1,near->proposed.voices()[0].age);
}
TEST(RenderTests, FullIdentityAndPitchSupport) {
    auto old=event(0); auto resumed=old; resumed.identity.musicalOccurrence=*MusicalPosition::create(7);
    auto otherActivation=old; otherActivation.identity.activation=activation(2);
    auto otherOnset=old; otherOnset.identity.onset=tick(1);
    auto out=render(renderer(),2,std::array{old,resumed,otherActivation,otherOnset}); CHECK(out); CHECK_EQUAL(4,out->proposed.voices().size());
    auto offs=std::array{old,resumed,otherActivation,otherOnset}; for(auto& e:offs) {e.frame=frame(2); e.kind=EventKind::Off;}
    auto tail=render(out->proposed,5,offs); CHECK(tail); CHECK(tail->proposed.voices().empty());
    for(int pitch:std::array{-1,128,127,120}) { auto fail=render(renderer(),1,std::array{event(0,EventKind::On,1,pitch)}); CHECK(!fail); CHECK(fail.error()==RenderError::UnsupportedPitch); }
    for(int pitch:std::array{0,69,127}) { auto ok=render(renderer(patch(),0,192000),1,std::array{event(0,EventKind::On,1,pitch)}); CHECK(ok); }
}
TEST(RenderTests, ErrorsAfterProgressAndExactRetry) {
    const auto r=renderer(); const auto before=r;
    const std::vector good{event(0),event(3,EventKind::Off)}; const auto input=good;
    auto control=render(r,6,good); CHECK(control);
    for(auto code:std::array{RenderError::DuplicateVoice,RenderError::UnknownVoice,RenderError::VoiceMismatch,RenderError::DuplicateOff}) {
        auto events=good;
        if(code==RenderError::DuplicateVoice) events={event(0),event(2)};
        if(code==RenderError::UnknownVoice) events={event(0),event(2,EventKind::Off,2)};
        if(code==RenderError::VoiceMismatch) events={event(0),event(2,EventKind::Off,1,70)};
        if(code==RenderError::DuplicateOff) events.push_back(event(4,EventKind::Off));
        const auto saved=events; auto fail=render(r,6,events); CHECK(!fail); CHECK(fail.error()==code); CHECK(events==saved); CHECK(r==before);
        auto retry=render(r,6,good); CHECK(retry); CHECK(*retry==*control); CHECK(good==input);
    }
    auto velocity=render(r,3,std::array{event(0),event(2,EventKind::Off,1,69,126)}); CHECK(!velocity); CHECK(velocity.error()==RenderError::VoiceMismatch);
    auto dupBad=render(r,3,std::array{event(0),event(2,EventKind::On,1,-1)},{3,1,2}); CHECK(!dupBad); CHECK(dupBad.error()==RenderError::DuplicateVoice);
    auto pitchCap=render(r,1,std::array{event(0,EventKind::On,1,-1)},{1,0,1}); CHECK(!pitchCap); CHECK(pitchCap.error()==RenderError::UnsupportedPitch);
}
TEST(RenderTests, SameFrameOrderingAndRetiredIdentityReuse) {
    auto on=event(0); auto off=event(0,EventKind::Off);
    auto reversed=render(renderer(),1,std::array{off,on}); CHECK(!reversed); CHECK(reversed.error()==RenderError::UnknownVoice);
    auto forward=render(renderer(),1,std::array{on,off}); CHECK(forward); CHECK(forward->proposed.voices().empty());
    for(unsigned release:std::array{0U,3U}) {
        const auto r=renderer(patch(0,0,1000,release)); auto out=render(r,1,std::array{on}); CHECK(out);
        const std::array events{event(1,EventKind::Off),event(1,EventKind::On,2)}; auto result=render(out->proposed,2,events,{1,1,2});
        if(release==0) { CHECK(result); CHECK(result->proposed.voices()[0].identity==events[1].identity); }
        else { CHECK(!result); CHECK(result.error()==RenderError::VoiceLimit); }
    }
    auto reuse=render(renderer(patch(0,0,1000,0)),3,std::array{on,event(1,EventKind::Off),event(1)}); CHECK(reuse); CHECK_EQUAL(1,reuse->proposed.voices().size()); CHECK_EQUAL(2,reuse->proposed.voices()[0].age);
}
TEST(RenderTests, EverySplitMatchesCompleteRuntimeAndPCM) {
    auto resumed=event(2,EventKind::On,2,72,64); resumed.identity.musicalOccurrence=*MusicalPosition::create(100);
    auto resumedOff=resumed; resumedOff.frame=frame(8); resumedOff.kind=EventKind::Off;
    const std::vector corpus{event(0),resumed,event(5,EventKind::Off),event(5,EventKind::On,3,60),resumedOff,event(12,EventKind::Off,3,60),event(15,EventKind::On,4,50)};
    const auto input=corpus; const auto r=renderer(); const auto before=r; auto whole=render(r,20,corpus); CHECK(whole);
    for(unsigned split=0;split<=20;++split) {
        std::vector<SampleEvent> left,right; for(const auto& e:corpus) (e.frame.value()<split?left:right).push_back(e);
        auto first=render(r,split,left); CHECK(first); auto second=render(first->proposed,20,right); CHECK(second);
        auto pcm=first->mono; pcm.insert(pcm.end(),second->mono.begin(),second->mono.end()); CHECK_EQUAL(whole->mono.size(),pcm.size());
        for(unsigned i=0;i<20;++i) DOUBLES_EQUAL(whole->mono[i],pcm[i],1e-6);
        CHECK(second->proposed==whole->proposed); CHECK(r==before); CHECK(corpus==input);
    }
    auto current=r; std::vector<float> pcm;
    for(unsigned i=0;i<20;++i) { std::vector<SampleEvent> e; for(const auto& x:corpus) if(x.frame.value()==i) e.push_back(x); auto out=render(current,i+1,e); CHECK(out); current=out->proposed; pcm.push_back(out->mono[0]); }
    CHECK(current==whole->proposed); CHECK(pcm==whole->mono);
}
TEST(RenderTests, ActualCrossTickQuantizationCollisionPreservesOrder) {
    const SampleClock clock{*SampleRate::create(8000),*BPM::create(999),*TicksPerQuarter::create(960),tick(0),frame(0)};
    auto on=expected(0,EventKind::On,1,0,69); auto off=expected(1,EventKind::Off,1,0,69);
    const std::array ticks{on,off,expected(1,EventKind::On,2,1,72)};
    const auto before=ticks; auto mapped=mapSampleEvents(clock,ticks,3); CHECK(mapped);
    CHECK((*mapped)[0].frame==frame(0)); CHECK((*mapped)[1].frame==frame(0)); CHECK((*mapped)[2].frame==frame(0));
    auto out=render(renderer(),1,*mapped,{1,1,3}); CHECK(out); CHECK_EQUAL(1,out->proposed.voices().size());
    CHECK(out->proposed.voices()[0].identity==ticks[2].identity); CHECK(ticks==before);
}
TEST(RenderTests, ReturnedStateAndPCMOutliveInputsAndAreIndependent) {
    auto make=[] { auto r=renderer(); const std::vector e{event(0)}; return render(r,3,e); };
    auto out=make(); CHECK(out); const auto saved=out->proposed;
    auto copy=*out; copy.mono[1]=0; CHECK(out->mono[1]!=0); CHECK(out->proposed==saved);
    auto later=render(copy.proposed,4); CHECK(later); CHECK(out->proposed==saved); CHECK(copy.proposed==saved);
}
