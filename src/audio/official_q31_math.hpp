// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fast_dsp_math.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace deluge::audio::official {

using q31_t = std::int32_t;
constexpr q31_t kOneQ31 = 2147483647;
constexpr q31_t kOneQ16 = 134217728; // Official filter.h ONE_Q16 (2^27, matches 288230376151711744 = 2^31 * 2^27)

// --- Exact Q31 Fixed-Point Primitives (Portable, Zero UB, Zero Globals) ---

inline q31_t mul32x32Rshift32(q31_t a, q31_t b) noexcept {
    return static_cast<q31_t>((static_cast<std::int64_t>(a) * static_cast<std::int64_t>(b)) >> 32);
}

inline q31_t mul32x32Rshift32Rounded(q31_t a, q31_t b) noexcept {
    return static_cast<q31_t>(((static_cast<std::int64_t>(a) * static_cast<std::int64_t>(b)) + 0x80000000LL) >> 32);
}

inline q31_t addSaturate(q31_t a, q31_t b) noexcept {
    const std::int64_t sum = static_cast<std::int64_t>(a) + static_cast<std::int64_t>(b);
    return static_cast<q31_t>(std::clamp<std::int64_t>(sum, -2147483648LL, 2147483647LL));
}

template <int Bits>
inline q31_t signedSaturate(std::int64_t x) noexcept {
    constexpr std::int64_t kMax = (1LL << (Bits - 1)) - 1LL;
    constexpr std::int64_t kMin = -(1LL << (Bits - 1));
    return static_cast<q31_t>(std::clamp<std::int64_t>(x, kMin, kMax));
}

template <int Shift>
inline q31_t lshiftAndSaturate(q31_t a) noexcept {
    const std::int64_t shifted = static_cast<std::int64_t>(a) << Shift;
    return static_cast<q31_t>(std::clamp<std::int64_t>(shifted, -2147483648LL, 2147483647LL));
}

inline q31_t increaseMagnitudeAndSaturate(q31_t a, int shift) noexcept {
    if (shift >= 0) {
        if (shift >= 31) return (a > 0) ? kOneQ31 : ((a < 0) ? -2147483647 - 1 : 0);
        const std::int64_t shifted = static_cast<std::int64_t>(a) << shift;
        return static_cast<q31_t>(std::clamp<std::int64_t>(shifted, -2147483648LL, 2147483647LL));
    }
    const int r = -shift;
    return (r >= 31) ? (a < 0 ? -1 : 0) : (a >> r);
}

// --- Exact Official Deluge ROM Lookup Tables (.rodata constexpr, 0 B .data/.bss) ---

inline constexpr std::array<std::int32_t, 65> kReleaseRateTable64{
    1959518848, 240577040, 126456408, 84972672, 63518640, 50408868, 41567836, 35202512,
    30400724,   26649400,  23637820,  21166812, 19102814, 17352918, 15850494, 14546511,
    13404089,   12394955,  11497068,  10692993, 9968758,  9313033,  8716538,  8171592,
    7671792,    7211749,   6786901,   6393359,  6027784,  5687299,  5369406,  5071928,
    4792960,    4530827,   4284050,   4051316,  3831462,  3623446,  3426337,  3239300,
    3061582,    2892503,   2731448,   2577859,  2431229,  2291096,  2157036,  2028664,
    1905625,    1787593,   1674270,   1565377,  1460662,  1359888,  1262836,  1169305,
    1079105,    992062,    908014,    826807,   748301,   672363,   598870,   527703,
    458757};

inline constexpr std::array<std::int32_t, 65> kTanTable{
    0,          6040817,    12087756,   18146962,   24224633,   30327039,   36460554,   42631679,
    48847074,   55113581,   61438264,   67828436,   74291696,   80835969,   87469544,   94201124,
    101039871,  107995463,  115078152,  122298831,  129669107,  137201382,  144908946,  152806078,
    160908164,  169231824,  177795063,  186617437,  195720245,  205126751,  214862435,  224955281,
    235436122,  246339020,  257701735,  269566249,  281979405,  294993645,  308667898,  323068637,
    338271146,  354361056,  371436208,  389608933,  409008861,  429786415,  452117178,  476207408,
    502301079,  530688941,  561720325,  595818723,  633502600,  675413648,  722355745,  775349708,
    835711820,  905169129,  986033315,  1081471022, 1195939485, 1335918723, 1511206022, 1737350377,
    2040599645};

inline q31_t lookupReleaseRate(q31_t input) noexcept {
    const int whichValue = (input >> 24) + 32;
    const q31_t howMuchFurther = static_cast<q31_t>((static_cast<std::uint32_t>(input) << 7) & 0x7FFFFFFFu);
    if (whichValue < 0) return kReleaseRateTable64[0];
    if (whichValue >= 64) return kReleaseRateTable64[64];
    const q31_t v1 = kReleaseRateTable64[static_cast<std::size_t>(whichValue)];
    const q31_t v2 = kReleaseRateTable64[static_cast<std::size_t>(whichValue + 1)];
    return (mul32x32Rshift32(v2, howMuchFurther) + mul32x32Rshift32(v1, kOneQ31 - howMuchFurther)) << 1;
}

inline q31_t instantTan(q31_t input) noexcept {
    if (input <= 0) return 0;
    const int whichValue = std::clamp<int>(static_cast<int>(input >> 25), 0, 63);
    const q31_t howMuchFurther = static_cast<q31_t>((static_cast<std::uint32_t>(input) << 6) & 0x7FFFFFFFu);
    const q31_t v1 = kTanTable[static_cast<std::size_t>(whichValue)];
    const q31_t v2 = kTanTable[static_cast<std::size_t>(whichValue + 1)];
    return (mul32x32Rshift32(v2, howMuchFurther) + mul32x32Rshift32(v1, kOneQ31 - howMuchFurther)) << 1;
}

// Exact Official getExp(presetValue, adjustment): 1 octave per 67108864 (2^26).
inline q31_t getExp(q31_t presetValue, q31_t adjustment) noexcept {
    const float octaves = static_cast<float>(adjustment) * (1.0f / 67108864.0f);
    const float scaled = static_cast<float>(presetValue) * fastExp2f(std::clamp(octaves, -24.0f, 24.0f));
    return static_cast<q31_t>(std::clamp(scaled, -2147483648.0f, 2147483520.0f));
}

// Exact Official envelope decay curves (decayTableSmall4 = 2^(-4*t), decayTableSmall8 = 2^(-8*t)).
inline q31_t getDecay4(std::uint32_t pos23) noexcept {
    const float t = std::clamp(static_cast<float>(pos23) * (1.0f / 8388608.0f), 0.0f, 1.0f);
    return static_cast<q31_t>(static_cast<float>(kOneQ31) * fastExp2f(-4.0f * t));
}

inline q31_t getDecay8(std::uint32_t pos23) noexcept {
    const float t = std::clamp(static_cast<float>(pos23) * (1.0f / 8388608.0f), 0.0f, 1.0f);
    return static_cast<q31_t>(static_cast<float>(kOneQ31) * fastExp2f(-8.0f * t));
}

inline q31_t getTanH(q31_t input, int saturationShift) noexcept {
    const float scale = static_cast<float>(1u << std::clamp(saturationShift, 0, 10));
    const float x = (static_cast<float>(input) / 2147483648.0f) * scale;
    const float y = fastTanhf(x);
    return static_cast<q31_t>(std::clamp(y * (2147483647.0f / scale), -2147483648.0f, 2147483520.0f));
}

// --- Exact Official Patcher Final Parameter Evaluators (functions.cpp) ---

inline q31_t getFinalParamVolume(q31_t neutralValue, q31_t patchedValue) noexcept {
    // Official functions.cpp: allows positivePatchedValue up to kOneQ31 ("4") for full FM mod & velocity headroom.
    const q31_t pos = std::clamp<q31_t>(addSaturate(patchedValue, 536870912), 0, kOneQ31);
    const std::int64_t sq64 = static_cast<std::int64_t>(pos >> 16) * static_cast<std::int64_t>(pos >> 15);
    const q31_t squared = static_cast<q31_t>(std::clamp<std::int64_t>(sq64, 0LL, static_cast<std::int64_t>(kOneQ31)));
    return lshiftAndSaturate<5>(mul32x32Rshift32(squared, neutralValue));
}

inline q31_t getFinalParamLinear(q31_t neutralValue, q31_t patchedValue) noexcept {
    const q31_t pos = std::clamp<q31_t>(addSaturate(patchedValue, 536870912), 0, kOneQ31);
    return lshiftAndSaturate<3>(mul32x32Rshift32(pos, neutralValue));
}

inline q31_t getFinalParamHybrid(q31_t neutralValue, q31_t patchedValue) noexcept {
    const q31_t pre = (neutralValue >> 2) + (patchedValue >> 1);
    return signedSaturate<29>(pre) << 2;
}

inline q31_t cableToLinear(q31_t runningTotal, q31_t sourceValue, q31_t cableStrength) noexcept {
    const q31_t scaled = mul32x32Rshift32(sourceValue, cableStrength);
    const q31_t madePos = addSaturate(scaled, 536870912);
    return lshiftAndSaturate<3>(mul32x32Rshift32(runningTotal, madePos));
}

inline q31_t cableToExp(q31_t runningTotal, q31_t sourceValue, q31_t cableStrength) noexcept {
    return addSaturate(runningTotal, mul32x32Rshift32(sourceValue, cableStrength));
}

// --- Exact Official Deluge Parameter IDs, Neutral Values & Preset Ranges ---

enum class OfficialParamId : std::uint8_t {
    // Volume params (multiplicative cables + squared)
    Volume = 0,
    GlobalVolumePostFx,
    OscAVolume,
    OscBVolume,
    NoiseVolume,
    Mod1Volume,
    Mod2Volume,
    VolumePostReverbSend,
    ReverbAmount,
    // Linear params (multiplicative cables + linear)
    LpfResonance,
    HpfResonance,
    Env1Sustain,
    Env2Sustain,
    DelayFeedback,
    Mod1Feedback,
    Mod2Feedback,
    Carrier1Feedback,
    Carrier2Feedback,
    // Hybrid params (bipolar additive)
    Pan,
    OscAPhaseWidth,
    OscBPhaseWidth,
    // Exp params (additive cables + getExp / lookupReleaseRate)
    LpfFreq,
    HpfFreq,
    Pitch,
    OscAPitch,
    OscBPitch,
    Mod1Pitch,
    Mod2Pitch,
    Env1Attack,
    Env1Decay,
    Env1Release,
    Env2Attack,
    Env2Decay,
    Env2Release,
    Lfo1Rate,
    Lfo2Rate,
    Count
};

inline constexpr std::size_t kOfficialParamCount = static_cast<std::size_t>(OfficialParamId::Count);

inline constexpr q31_t officialParamNeutral(OfficialParamId p) noexcept {
    switch (p) {
        case OfficialParamId::Volume:
        case OfficialParamId::GlobalVolumePostFx:
        case OfficialParamId::OscAVolume:
        case OfficialParamId::OscBVolume:
        case OfficialParamId::NoiseVolume:
        case OfficialParamId::VolumePostReverbSend:
        case OfficialParamId::ReverbAmount: return 134217728;
        case OfficialParamId::Mod1Volume:
        case OfficialParamId::Mod2Volume: return 33554432;
        case OfficialParamId::LpfResonance:
        case OfficialParamId::HpfResonance: return 25 * 10737418;
        case OfficialParamId::Env1Sustain:
        case OfficialParamId::Env2Sustain:
        case OfficialParamId::DelayFeedback: return 1073741824;
        case OfficialParamId::Mod1Feedback:
        case OfficialParamId::Mod2Feedback:
        case OfficialParamId::Carrier1Feedback:
        case OfficialParamId::Carrier2Feedback: return 5931642;
        case OfficialParamId::Pan:
        case OfficialParamId::OscAPhaseWidth:
        case OfficialParamId::OscBPhaseWidth: return 0;
        case OfficialParamId::LpfFreq: return 2000000;
        case OfficialParamId::HpfFreq: return 2672947;
        case OfficialParamId::Pitch:
        case OfficialParamId::OscAPitch:
        case OfficialParamId::OscBPitch:
        case OfficialParamId::Mod1Pitch:
        case OfficialParamId::Mod2Pitch: return 16777216;
        case OfficialParamId::Env1Attack:
        case OfficialParamId::Env2Attack: return 4096;
        case OfficialParamId::Env1Decay:
        case OfficialParamId::Env2Decay: return 70 << 9;
        case OfficialParamId::Env1Release:
        case OfficialParamId::Env2Release: return 140 << 9;
        case OfficialParamId::Lfo1Rate:
        case OfficialParamId::Lfo2Rate: return 121739;
        default: return 0;
    }
}

inline constexpr q31_t officialParamRange(OfficialParamId p) noexcept {
    switch (p) {
        case OfficialParamId::Env1Attack:
        case OfficialParamId::Env2Attack: return 805306368;  // 536870912 * 1.5
        case OfficialParamId::LpfFreq: return 751619276;     // 536870912 * 1.4
        case OfficialParamId::Pitch:
        case OfficialParamId::OscAPitch:
        case OfficialParamId::OscBPitch:
        case OfficialParamId::Mod1Pitch:
        case OfficialParamId::Mod2Pitch: return 536870912;
        default: return 1073741824;
    }
}

} // namespace deluge::audio::official
