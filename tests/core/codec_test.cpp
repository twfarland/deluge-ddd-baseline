// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec_fixture.hpp"
#include "CppUTest/TestHarness.h"
#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)
using namespace codec_fixture;
namespace {
using Code=CodecErrorCode;
void rejects(const std::vector<std::byte>& bytes, CodecLimits cap, Code code) {
    const auto before=bytes; auto r=decodeClip(bytes,cap); CHECK(!r); CHECK(r.error().code==code); CHECK(bytes==before);
}
void mutation(std::size_t index,unsigned value,Code code=Code::InvalidRecord) {
    auto bytes=golden(); bytes[index]=static_cast<std::byte>(value); rejects(bytes,limits,code);
}
}
TEST_GROUP(Codec) {};
TEST(Codec, IndependentLiteralGoldenAndOwnedLifetime) {
    const auto c=authored(); const auto before=c;
    auto encoded=encodeClip(c,limits); CHECK(encoded); CHECK(*encoded==golden()); CHECK(c==before);
    auto decoded=[] { auto b=golden(); return decodeClip(b,limits); }();
    CHECK(decoded); CHECK(*decoded==c); CHECK(*encodeClip(*decoded,limits)==golden());
}
TEST(Codec, MaximumIdentityAndOnsetAndSmallIteration) {
    const auto n=*Note::create(*NoteId::create(UINT32_MAX),*TickPosition::create(UINT32_MAX-1),
        *Pitch::create(INT32_MAX),*Velocity::create(127),FiniteGate{*TickDuration::create(1)},*Iteration::create(1,2));
    const auto c=*Clip::create(*ClipId::create(UINT32_MAX),*TickDuration::create(UINT32_MAX),std::array{n});
    auto e=encodeClip(c,{39,1}); CHECK(e); auto d=decodeClip(*e,{39,1}); CHECK(d); CHECK(*d==c);
}
TEST(Codec, EmptyAndFiniteLimitsPrecedence) {
    const auto empty=clip(); const auto c=authored();
    auto e=encodeClip(empty,{18,0}); CHECK(e); CHECK_EQUAL(18,e->size()); CHECK(decodeClip(*e,{18,0}));
    CHECK(encodeClip(empty,{0,0}).error().code==Code::ByteLimit);
    CHECK(encodeClip(c,{0,0}).error().code==Code::NoteLimit);
    CHECK(encodeClip(c,{102,3}).error().code==Code::NoteLimit);
    CHECK(encodeClip(c,{101,4}).error().code==Code::ByteLimit);
    rejects(golden(),{101,0},Code::ByteLimit); rejects(golden(),{102,3},Code::NoteLimit);
    rejects({}, {0,0},Code::Truncated);
    auto count=golden(); count.resize(18); for(unsigned i=14;i<18;++i) count[i]=std::byte{255};
    rejects(count,{SIZE_MAX,0},Code::NoteLimit);
    rejects(count,{SIZE_MAX,SIZE_MAX},sizeof(std::size_t)==4?Code::LengthOverflow:Code::Truncated);
    rejects(count,{102,SIZE_MAX},sizeof(std::size_t)==4?Code::LengthOverflow:Code::ByteLimit);
    auto needs=golden(); needs.resize(18); rejects(needs,{101,4},Code::ByteLimit);
}
TEST(Codec, EveryTruncationAndHeaderErrors) {
    const auto g=golden();
    for(std::size_t n=0;n<g.size();++n) rejects(std::vector<std::byte>(g.begin(),g.begin()+static_cast<std::ptrdiff_t>(n)),limits,Code::Truncated);
    auto trailing=g; trailing.push_back(std::byte{}); rejects(trailing,{103,4},Code::TrailingBytes);
    mutation(0,0,Code::BadMagic); mutation(4,2,Code::UnsupportedVersion); mutation(5,1,Code::UnsupportedVersion);
}
TEST(Codec, CanonicalTagsAndScalarFactories) {
    mutation(31,255); mutation(57,255); mutation(78,255); mutation(99,255);
}
TEST(Codec, InvalidPayloadsAndAggregateFactories) {
    mutation(31,2); mutation(36,4); mutation(37,1); mutation(38,1);
    mutation(52,0); mutation(53,1); mutation(58,0); mutation(59,1);
    mutation(79,94); mutation(80,1); mutation(100,9); mutation(101,1);
    mutation(30,0); mutation(30,128);
    auto b=golden(); for(unsigned i=18;i<22;++i) b[i]=std::byte{}; rejects(b,limits,Code::InvalidRecord);
    b=golden(); for(unsigned i=32;i<36;++i) b[i]=std::byte{}; rejects(b,limits,Code::InvalidRecord);
    b=golden(); for(unsigned i=6;i<10;++i) b[i]=std::byte{}; rejects(b,limits,Code::InvalidComposition);
    b=golden(); for(unsigned i=10;i<14;++i) b[i]=std::byte{}; rejects(b,limits,Code::InvalidComposition);
    b=golden(); b[39]=std::byte{9}; rejects(b,limits,Code::InvalidComposition); // duplicate ID
    b=golden(); b[10]=std::byte{2}; for(unsigned i=11;i<14;++i) b[i]=std::byte{}; rejects(b,limits,Code::InvalidComposition);
    b=golden(); b[22]=std::byte{1}; rejects(b,limits,Code::InvalidRecord); // finite end overflow
    b=golden(); b[43]=std::byte{1}; rejects(b,limits,Code::InvalidRecord); // sustain onset
    b=golden(); // duplicate same-pitch onset
    for(unsigned i=0;i<4;++i) { b[85+i]=b[64+i]; b[89+i]=b[68+i]; }
    rejects(b,limits,Code::InvalidComposition);
    b=golden(); for(unsigned i=0;i<4;++i) b[68+i]=b[47+i]; rejects(b,limits,Code::InvalidComposition); // sustain collision
}
TEST(Codec, DeterministicMutationAndArbitraryCorpus) {
    auto check=[](const std::vector<std::byte>& b) {
        const auto before=b; auto d=decodeClip(b,{256,8}); CHECK(b==before);
        if(d) { auto e=encodeClip(*d,{256,8}); CHECK(e); CHECK(*e==b); auto again=decodeClip(*e,{256,8}); CHECK(again); CHECK(*again==*d); }
    };
    const auto g=golden();
    for(std::size_t i=0;i<g.size();++i) for(unsigned v=0;v<256;++v) { auto b=g; b[i]=static_cast<std::byte>(v); check(b); }
    std::uint32_t seed=0x19283746;
    for(unsigned n=0;n<2000;++n) {
        seed=seed*1664525U+1013904223U; std::vector<std::byte> b(seed%257);
        for(auto& v:b) { seed=seed*1664525U+1013904223U; v=static_cast<std::byte>(seed>>24); }
        check(b);
    }
}
