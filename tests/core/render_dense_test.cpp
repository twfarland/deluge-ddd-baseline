// SPDX-License-Identifier: GPL-3.0-or-later
#include "render_fixture.hpp"
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace render_fixture;
TEST_GROUP(RenderDense) {};
TEST(RenderDense, DenseSameFrameReuseAndCompleteIdentityIndex) {
    const auto r = renderer(patch(0,0,1000,0));
    std::vector<SampleEvent> events;
    // All 4096 deliveries occur before one sample, with only one retained slot.
    // Include high field bits and absent vs engaged-zero occurrence keys.
    for (unsigned i=0; i<1024; ++i) {
        auto on=event(0,EventKind::On,i+1);
        on.identity.activation=*ActivationId::create(UINT64_MAX-i);
        on.identity.onset=tick(UINT64_MAX-i);
        auto off=on; off.kind=EventKind::Off;
        events.push_back(on); events.push_back(off);
        on.identity.musicalOccurrence=*MusicalPosition::create(0);
        off.identity=on.identity;
        events.push_back(on); events.push_back(off);
    }
    events.push_back(event(0,EventKind::On,UINT32_MAX,60,64));
    const auto saved=events, beforeEvents=events;
    const auto before=r;
    auto control=render(r,2,events,{2,1,events.size()}); CHECK(control);
    CHECK_EQUAL(1,control->proposed.voices().size());
    CHECK(control->proposed.voices()[0].identity==events.back().identity);
    CHECK_EQUAL(2,control->proposed.voices()[0].age);
    CHECK(r==before); CHECK(events==saved);
    auto bad=events; bad.push_back(events.back()); const auto badBefore=bad;
    auto failed=render(r,2,bad,{2,1,bad.size()}); CHECK(!failed);
    CHECK(failed.error()==RenderError::DuplicateVoice); CHECK(bad==badBefore); CHECK(r==before);
    auto retry=render(r,2,events,{2,1,events.size()}); CHECK(retry); CHECK(*retry==*control); CHECK(events==beforeEvents);
    auto first=render(r,1,events,{1,1,events.size()}); CHECK(first);
    auto second=render(first->proposed,2,{}, {1,1,0}); CHECK(second);
    CHECK(second->proposed==control->proposed); CHECK(first->mono[0]==control->mono[0]); CHECK(second->mono[0]==control->mono[1]);
}
TEST(RenderDense, SimultaneousRetirementPreservesSurvivorAndAppendOrder) {
    for (unsigned release:std::array{0U,3U}) {
        const auto r=renderer(patch(0,0,1000,release,10));
        std::vector<SampleEvent> events;
        for(unsigned i=1;i<=96;++i) events.push_back(event(0,EventKind::On,i,69,127));
        // Leave interior/last survivors. Reverse retirement order exercises both
        // neighbors, including unlinking head and tail without shifting storage.
        for(unsigned i=96;i>0;--i) if(i!=17 && i!=48 && i!=95) events.push_back(event(2,EventKind::Off,i));
        events.push_back(event(5,EventKind::On,100,69,127));
        const auto input=events; const auto before=r;
        auto whole=render(r,7,events,{7,97,events.size()}); CHECK(whole);
        CHECK_EQUAL(4,whole->proposed.voices().size());
        const unsigned ids[]{17,48,95,100};
        for(unsigned i=0;i<4;++i) {
            const auto& voice=whole->proposed.voices()[i];
            CHECK(voice.identity==event(0,EventKind::On,ids[i]).identity);
            CHECK_EQUAL(i==3?2:7,voice.age); CHECK(!voice.releasing);
            DOUBLES_EQUAL(1,voice.lastLevel,0); CHECK_EQUAL(0,voice.releaseAge);
        }
        // Three survivors at phase 5*440/8000; newly appended voice starts at 0.
        // Independent numeric golden; retirement has completed in both cases.
        DOUBLES_EQUAL(.029630650217854,whole->mono[5],1e-6);
        for(unsigned split=0;split<=7;++split) {
            std::vector<SampleEvent> left,right;
            for(const auto& e:events) (e.frame.value()<split?left:right).push_back(e);
            auto a=render(r,split,left,{7,97,events.size()}); CHECK(a);
            auto b=render(a->proposed,7,right,{7,97,events.size()}); CHECK(b);
            auto pcm=a->mono; pcm.insert(pcm.end(),b->mono.begin(),b->mono.end());
            CHECK(b->proposed==whole->proposed);
            for(unsigned i=0;i<7;++i) DOUBLES_EQUAL(whole->mono[i],pcm[i],1e-6);
            CHECK(r==before); CHECK(events==input);
        }
        auto offs=events; offs.clear();
        for(unsigned id:ids) offs.push_back(event(7,EventKind::Off,id));
        auto silence=render(whole->proposed,11,offs,{4,4,4}); CHECK(silence);
        CHECK(silence->proposed.voices().empty()); DOUBLES_EQUAL(0,silence->mono.back(),0);
    }
}
