// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "codec.hpp"
#include "performance_fixture.hpp"
namespace codec_fixture {
using namespace performance_fixture;
inline constexpr CodecLimits limits{102,4};
// Independent literal wire oracle: authored order 9,2,7,4, not sorted.
inline std::vector<std::byte> golden() {
    constexpr unsigned char raw[]{
        0x44,0x43,0x4c,0x50,1,0,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,4,0,0,0,
        9,0,0,0,0,0,0,0,0,0,0,0x80,1,0,0xff,0xff,0xff,0xff,0,0,0,
        2,0,0,0,0,0,0,0,0xff,0xff,0xff,0x7f,127,1,0,0,0,0,1,5,0,
        7,0,0,0,2,0,0,0,0xff,0xff,0xff,0xff,90,0,1,0,0,0,2,95,0,
        4,0,0,0,1,0,0,0,0,0,0,0,90,0,2,0,0,0,3,8,8};
    std::vector<std::byte> out; for(auto v:raw) out.push_back(static_cast<std::byte>(v)); return out;
}
inline Clip authored() {
    const std::array notes{
        *Note::create(*NoteId::create(9),*TickPosition::create(0),*Pitch::create(INT32_MIN),*Velocity::create(1),FiniteGate{*TickDuration::create(UINT32_MAX)}),
        *Note::create(*NoteId::create(2),*TickPosition::create(0),*Pitch::create(INT32_MAX),*Velocity::create(127),SustainedLoop{},FreshPercent{*Percent::create(5)}),
        note(7,2,1,-1,LatchedPercent{*Percent::create(95)}),note(4,1,2,0,*Iteration::create(8,8))};
    return *Clip::create(*ClipId::create(UINT32_MAX),*TickDuration::create(UINT32_MAX),notes);
}
}
