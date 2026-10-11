// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "codec_fixture.hpp"
#include <optional>
#include <cstdio>
#include <new>
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace codec_fixture;
namespace ao=allocation_observer;
namespace {
template<class Call, class Guard> void sweep(const char* name, Call call, Guard guard) {
    const auto outside=ao::live; std::size_t m=0;
    {
        using Result=decltype(call()); std::optional<Result> control;
        { ao::Scope scope; control.emplace(call()); }
        m=ao::observed; CHECK(m>0); CHECK(!ao::hit); CHECK(control->has_value()); CHECK(guard());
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
    std::printf("\nALLOCATION_SWEEP {\"operation\":\"%s\",\"allocations\":%zu,\"failures\":%zu,\"unchanged\":true,\"balanced\":true,\"sentinel\":true}\n",name,m,m);
}
}
TEST_GROUP(CodecAllocation) {};
TEST(CodecAllocation, EncodeClip) {
    const auto c=authored(), before=c;
    sweep("encode-clip",[&]{return encodeClip(c,limits);},[&]{return c==before;});
    CHECK(*encodeClip(c,limits)==golden());
    std::optional<decltype(encodeClip(c,limits))> rejection;
    { ao::Scope scope(1); rejection.emplace(encodeClip(c,{0,0})); }
    CHECK(!ao::armed); CHECK(!rejection->has_value());
    CHECK(rejection->error().code==CodecErrorCode::NoteLimit);
    CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit);
    { ao::Scope scope(1); rejection.emplace(encodeClip(c,{101,4})); }
    CHECK(!ao::armed); CHECK(!rejection->has_value());
    CHECK(rejection->error().code==CodecErrorCode::ByteLimit);
    CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit);
}
TEST(CodecAllocation, DecodeClip) {
    const auto b=golden(), before=b;
    sweep("decode-clip",[&]{return decodeClip(b,limits);},[&]{return b==before;});
    CHECK(*decodeClip(b,limits)==authored());
    // Structural/count rejects must not allocate even with an armed first failure.
    auto huge=b; huge.resize(18); for(unsigned i=14;i<18;++i) huge[i]=std::byte{255};
    std::optional<decltype(decodeClip(b,limits))> rejection;
    { ao::Scope scope(1); rejection.emplace(decodeClip(huge,{102,4})); }
    CHECK(!ao::armed); CHECK(!rejection->has_value());
    CHECK(rejection->error().code==CodecErrorCode::NoteLimit);
    CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit);
    { ao::Scope scope(1); rejection.emplace(decodeClip(huge,{SIZE_MAX,SIZE_MAX})); }
    CHECK(!ao::armed); CHECK(!rejection->has_value());
    CHECK(rejection->error().code==(sizeof(std::size_t)==4
        ? CodecErrorCode::LengthOverflow : CodecErrorCode::Truncated));
    CHECK_EQUAL(0,ao::observed); CHECK(!ao::hit);
}
