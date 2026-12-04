// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "render_fixture.hpp"
#include <optional>
#include <cstdio>
#include <new>
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace render_fixture;
namespace ao=allocation_observer;
TEST_GROUP(RenderAllocation) {};
TEST(RenderAllocation, RenderBlock) {
    const auto p=patch(); const auto pBefore=p;
    auto sounding=render(renderer(p),4,std::array{event(0)}); CHECK(sounding);
    const auto current=sounding->proposed; const auto before=current;
    CHECK_EQUAL(4,current.voices()[0].age); DOUBLES_EQUAL(.22,current.voices()[0].phaseCycles,1e-12); DOUBLES_EQUAL(.5,current.voices()[0].lastLevel,0);
    auto resumed=event(5,EventKind::On,2,72,64); resumed.identity.musicalOccurrence=*MusicalPosition::create(80);
    auto off=resumed; off.frame=frame(9); off.kind=EventKind::Off;
    const std::vector input{event(4,EventKind::Off),resumed,event(7,EventKind::On,3,60),off}; const auto inputBefore=input;
    auto call=[&]{return render(current,12,input,{8,3,4});};
    auto guard=[&]{return current==before && input==inputBefore && p==pBefore;};
    const auto outside=ao::live; std::size_t m=0;
    {
        using Result=decltype(call()); std::optional<Result> control;
        { ao::Scope scope; control.emplace(call()); }
        m=ao::observed; CHECK(m>0); CHECK(!ao::hit); CHECK(control->has_value()); CHECK(guard());
        CHECK_EQUAL(8,(*control)->mono.size()); CHECK_EQUAL(1,(*control)->proposed.voices().size());
        DOUBLES_EQUAL(.327429083576,(*control)->mono[0],1e-6);
        CHECK((*control)->proposed.voices()[0].identity==input[2].identity);
        for(std::size_t ordinal=1;ordinal<=m;++ordinal) {
            const auto baseline=ao::live; std::optional<Result> failed; bool threw=false;
            try { ao::Scope scope(ordinal); failed.emplace(call()); } catch(const std::bad_alloc&) { threw=true; }
            CHECK(threw); CHECK(ao::hit); CHECK_EQUAL(ordinal,ao::observed); CHECK(!ao::armed); CHECK(!failed);
            CHECK_EQUAL(baseline,ao::live); CHECK(guard());
            auto retry=call(); CHECK(retry); CHECK(*retry==**control); CHECK(guard());
        }
        std::optional<Result> sentinel;
        { ao::Scope scope(m+1); sentinel.emplace(call()); }
        CHECK(!ao::hit); CHECK_EQUAL(m,ao::observed); CHECK(sentinel->has_value()); CHECK(**sentinel==**control); CHECK(guard());
    }
    CHECK_EQUAL(outside,ao::live);
    std::optional<decltype(call())> rejected;
    { ao::Scope scope(1); rejected.emplace(render(current,12,input,{7,3,4})); }
    CHECK(!rejected->has_value()); CHECK(rejected->error()==RenderError::FrameLimit); CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit); CHECK(guard());
    std::printf("\nALLOCATION_SWEEP {\"operation\":\"render-block\",\"allocations\":%zu,\"failures\":%zu,\"unchanged\":true,\"balanced\":true,\"sentinel\":true}\n",m,m);
}
