// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace deluge::adapters::dsp {

using q31_t = std::int32_t;
inline constexpr q31_t ONE_Q31 = std::numeric_limits<q31_t>::max();

inline q31_t q31_from_float(float x) noexcept {
    const float clamped = std::clamp(x, -1.0f, 1.0f);
    if (clamped >= 1.0f) return ONE_Q31;
    if (clamped <= -1.0f) return std::numeric_limits<q31_t>::min();
    return static_cast<q31_t>(std::llround(static_cast<double>(clamped) * 2147483648.0));
}

inline float q31_to_float(q31_t x) noexcept {
    return static_cast<float>(static_cast<double>(x) / 2147483648.0);
}

inline q31_t multiply_32x32_rshift32(q31_t a, q31_t b) noexcept {
#if defined(__arm__) && !defined(__thumb__)
    q31_t out;
    __asm__("smmul %0, %1, %2" : "=r"(out) : "r"(a), "r"(b));
    return out;
#else
    return static_cast<q31_t>((static_cast<std::int64_t>(a) * static_cast<std::int64_t>(b)) >> 32);
#endif
}

inline q31_t multiply_32x32_rshift32_rounded(q31_t a, q31_t b) noexcept {
#if defined(__arm__) && !defined(__thumb__)
    q31_t out;
    __asm__("smmulr %0, %1, %2" : "=r"(out) : "r"(a), "r"(b));
    return out;
#else
    const std::int64_t prod = static_cast<std::int64_t>(a) * static_cast<std::int64_t>(b);
    return static_cast<q31_t>((prod + (1LL << 31)) >> 32);
#endif
}

inline q31_t add_saturate(q31_t a, q31_t b) noexcept {
#if defined(__arm__) && !defined(__thumb__)
    q31_t out;
    __asm__("qadd %0, %1, %2" : "=r"(out) : "r"(a), "r"(b));
    return out;
#else
    const std::int64_t sum = static_cast<std::int64_t>(a) + static_cast<std::int64_t>(b);
    return static_cast<q31_t>(std::clamp<std::int64_t>(
        sum, std::numeric_limits<q31_t>::min(), std::numeric_limits<q31_t>::max()));
#endif
}

inline q31_t subtract_saturate(q31_t a, q31_t b) noexcept {
#if defined(__arm__) && !defined(__thumb__)
    q31_t out;
    __asm__("qsub %0, %1, %2" : "=r"(out) : "r"(a), "r"(b));
    return out;
#else
    const std::int64_t diff = static_cast<std::int64_t>(a) - static_cast<std::int64_t>(b);
    return static_cast<q31_t>(std::clamp<std::int64_t>(
        diff, std::numeric_limits<q31_t>::min(), std::numeric_limits<q31_t>::max()));
#endif
}

template <int Bits>
inline q31_t signed_saturate(q31_t x) noexcept {
    static_assert(Bits >= 1 && Bits <= 32);
    if constexpr (Bits == 32) {
        return x;
    } else {
        constexpr std::int64_t kMax = (1LL << (Bits - 1)) - 1;
        constexpr std::int64_t kMin = -(1LL << (Bits - 1));
        return static_cast<q31_t>(std::clamp<std::int64_t>(x, kMin, kMax));
    }
}

} // namespace deluge::adapters::dsp
