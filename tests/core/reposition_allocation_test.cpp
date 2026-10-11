// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "performance_fixture.hpp"
#include <optional>
#include <cstdio>
#include <new>
#include "CppUTest/TestHarness.h"
// Checked results/optionals expose explicit bool.
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace performance_fixture;
namespace ao=allocation_observer;
namespace {
struct Fixture {
    const std::array<int,4> tickets{0,19,0,0};
    std::size_t offset=1;
    Clip authored=clip(std::array{note(1,4,10,60,FreshPercent{*Percent::create(50)}),drone(),note(3,2,2,65)});
    ClipPlayer current=repositionClip(player(authored),tick(0),*MusicalPosition::create(12),activation(2))->player;
    Fixture() { if (!current.schedule(tick(0),tick(5),tickets)) std::abort(); }
    auto call() const { return repositionClip(current,tick(5),*MusicalPosition::create(26),activation(3)); }
};
bool equal(const RepositionedClip& a,const RepositionedClip& b) {
    return a.player.snapshot()==b.player.snapshot() && a.player.state()==b.player.state() && a.releases==b.releases;
}
}
TEST_GROUP(RepositionAllocation) {};
TEST(RepositionAllocation, ObservedOrdinalsAndImmediateRetry) {
    const auto outside=ao::live;
    std::size_t m=0;
    {
        Fixture control; const auto before=control.current.state(); const auto snapshot=control.current.snapshot();
        CHECK(!before.sounding.empty()); CHECK(before.history[9]); CHECK(before.nextOnsets[0]);
        CHECK(before.musicalOrigin==*MusicalPosition::create(12));
        using Result=decltype(control.call()); std::optional<Result> result;
        { ao::Scope scope; result.emplace(control.call()); }
        m=ao::observed; CHECK(m>0); CHECK(!ao::hit); CHECK(result->has_value());
        CHECK(!(**result).releases.empty()); CHECK(control.current.state()==before); CHECK(control.current.snapshot()==snapshot);
        for (std::size_t ordinal=1;ordinal<=m;++ordinal) {
            Fixture f; const auto state=f.current.state(); const auto clipBefore=f.current.snapshot();
            const auto tickets=f.tickets; const auto offset=f.offset; const auto baseline=ao::live;
            std::optional<Result> failed; bool threw=false;
            try { ao::Scope scope(ordinal); failed.emplace(f.call()); }
            catch (const std::bad_alloc&) { threw=true; }
            CHECK(threw); CHECK(ao::hit); CHECK_EQUAL(ordinal,ao::observed); CHECK(!ao::armed); CHECK(!failed);
            CHECK_EQUAL(baseline,ao::live); CHECK(f.current.state()==state); CHECK(f.current.snapshot()==clipBefore);
            CHECK(f.authored==snapshot); CHECK(f.tickets==tickets); CHECK_EQUAL(offset,f.offset);
            auto retry=f.call(); CHECK(retry); CHECK(equal(*retry,**result));
            CHECK(f.current.state()==state); CHECK(f.current.snapshot()==clipBefore); CHECK(f.tickets==tickets); CHECK_EQUAL(offset,f.offset);
        }
        Fixture sentinel; std::optional<Result> success;
        { ao::Scope scope(m+1); success.emplace(sentinel.call()); }
        CHECK(!ao::hit); CHECK_EQUAL(m,ao::observed); CHECK(success->has_value()); CHECK(equal(**success,**result));
        CHECK(sentinel.current.state()==before); CHECK(sentinel.current.snapshot()==snapshot);
        CHECK(sentinel.authored==snapshot); CHECK(sentinel.tickets==control.tickets); CHECK_EQUAL(control.offset,sentinel.offset);
    }
    CHECK_EQUAL(outside,ao::live);
    std::printf("\nALLOCATION_SWEEP {\"operation\":\"reposition\",\"allocations\":%zu,\"failures\":%zu,\"unchanged\":true,\"balanced\":true,\"sentinel\":true}\n",m,m);
}
