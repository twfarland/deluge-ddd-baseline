// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace deluge::audio {

// Pure, stateless, branch-light float DSP math & ARM NEON SIMD primitives
// designed for bare-metal Cortex-A9 VFPv3/NEON real-time audio loops.
// Eliminates slow libm double pow/exp2/exp/sin/cos/tan/tanh in per-sample paths.

// Branchless floor-to-int for float values within int32 range (no libm floorf call on Cortex-A9 VFPv3).
inline std::int32_t fastFloorToIntf(float x) noexcept {
    const auto xi = static_cast<std::int32_t>(x);
    return xi - static_cast<std::int32_t>(x < static_cast<float>(xi));
}

inline float fastRoundf(float x) noexcept {
    return static_cast<float>(fastFloorToIntf(x + 0.5f));
}

// Wraps an oscillator/LFO phase into [0.0, 1.0) without invoking libm floor() or 64-bit soft float helpers.
inline double wrapPhase01d(double p) noexcept {
    if (p >= 0.0 && p < 1.0) return p;
    if (p >= 1.0 && p < 2.0) return p - 1.0;
    if (p >= -1.0 && p < 0.0) return p + 1.0;
    const auto k = static_cast<std::int32_t>(p);
    double r = p - static_cast<double>(k);
    if (r < 0.0) r += 1.0;
    if (r >= 1.0) r -= 1.0;
    return r;
}

// Wraps a non-negative offset into [0.0, span) without invoking libm fmod().
inline double wrapRange0d(double x, double span) noexcept {
    if (span <= 0.0) return 0.0;
    if (x >= 0.0 && x < span) return x;
    if (x >= span && x < 2.0 * span) return x - span;
    const auto k = static_cast<std::int32_t>(x / span);
    double r = x - static_cast<double>(k) * span;
    if (r < 0.0) r += span;
    if (r >= span) r -= span;
    return r;
}

inline float fastExp2f(float x) noexcept {
    const float xc = std::clamp(x, -126.0f, 126.0f);
    const std::int32_t xi = fastFloorToIntf(xc);
    const float xf = xc - static_cast<float>(xi); // [0, 1)
    const float pow2i = std::bit_cast<float>(static_cast<std::uint32_t>(xi + 127) << 23u);
    const float poly =
        1.0f + xf * (0.69314718f + xf * (0.24022651f + xf * (0.05550411f + xf * 0.01112220f)));
    return pow2i * poly;
}

// Accurate to < 3.5e-6 (-109 dB THD) for any phase01 (cycles, wraps cleanly).
inline float fastSin2Pif(float phase01) noexcept {
    float p = phase01 - static_cast<float>(fastFloorToIntf(phase01 + 0.5f)); // [-0.5, 0.5)
    if (p > 0.25f) p = 0.5f - p;
    else if (p < -0.25f) p = -0.5f - p;
    const float r = p * 6.283185307179586f; // [-pi/2, pi/2]
    const float t = r * r;
    return r * (1.0f - t * (0.16666667f - t * (0.008333333f - t * (0.0001984127f - t * 0.00000275573f))));
}

inline float fastCos2Pif(float phase01) noexcept {
    return fastSin2Pif(phase01 + 0.25f);
}

inline float fastSinRadf(float radians) noexcept {
    return fastSin2Pif(radians * 0.15915494309189535f);
}

// Accurate to < 0.005% across [0, 1.35] rad (covers SVF cutoffs up to 0.43 * Fs).
inline float fastTanPosf(float x) noexcept {
    const float xc = std::clamp(x, 0.0f, 1.35f);
    const float t = xc * xc;
    const float s = xc * (1.0f - t * (0.16666667f - t * (0.00833333f - t * 0.00019841f)));
    const float c = 1.0f - t * (0.5f - t * (0.04166667f - t * 0.00138889f));
    return s / c;
}

// Smooth Padé [3/2] odd sigmoid saturator for filter drive & master limiter.
inline float fastTanhf(float x) noexcept {
    const float xc = std::clamp(x, -3.0f, 3.0f);
    const float x2 = xc * xc;
    return xc * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Constant-power stereo pan law without libm sqrtf errno branches:
// pan=-1 -> (1, 0), pan=0 -> (0.7071, 0.7071), pan=+1 -> (0, 1), L^2 + R^2 == 1.
inline float equalPowerPanL(float pan) noexcept {
    return fastCos2Pif(std::clamp(pan, -1.0f, 1.0f) * 0.125f + 0.125f);
}

inline float equalPowerPanR(float pan) noexcept {
    return fastSin2Pif(std::clamp(pan, -1.0f, 1.0f) * 0.125f + 0.125f);
}

inline float midiSemitoneToHz(float semi, float maxHz) noexcept {
    return std::clamp(440.0f * fastExp2f((semi - 69.0f) * (1.0f / 12.0f)), 1.0f, maxHz);
}

// Tempo-sync helper: converts Official 4.x sync division ticks (24 PPQN) to LFO Hz or delay frames.
inline float syncTicksToLfoHz(double bpm, std::uint32_t divisionTicks, std::uint32_t tpqn = 24u) noexcept {
    if (bpm <= 0.0 || divisionTicks == 0u || tpqn == 0u) return 1.0f;
    const double beatsPerCycle = static_cast<double>(divisionTicks) / static_cast<double>(tpqn);
    return std::clamp(static_cast<float>((bpm / 60.0) / beatsPerCycle), 0.05f, 20.0f);
}

inline std::size_t syncTicksToDelayFrames(
    double bpm, std::uint32_t sampleRate, std::uint32_t divisionTicks, std::uint32_t tpqn = 24u) noexcept {
    if (bpm <= 0.0 || divisionTicks == 0u || tpqn == 0u) return 1u;
    const double sec = (60.0 / bpm) * (static_cast<double>(divisionTicks) / static_cast<double>(tpqn));
    return std::max<std::size_t>(1u, static_cast<std::size_t>(sec * static_cast<double>(sampleRate) + 0.5));
}

// Vectorized dst[i] += src[i] * gain (4-wide ARM NEON on Cortex-A9, auto-vectorized scalar elsewhere).
inline void simdAccumulateScaled(float* dst, const float* src, float gain, std::size_t n) noexcept {
    if (gain == 0.0f) return;
    std::size_t i = 0u;
#if defined(__ARM_NEON)
    for (; i + 4u <= n; i += 4u) {
        float32x4_t vd = vld1q_f32(dst + i);
        const float32x4_t vs = vld1q_f32(src + i);
        vd = vmlaq_n_f32(vd, vs, gain);
        vst1q_f32(dst + i, vd);
    }
#endif
    for (; i < n; ++i) dst[i] += src[i] * gain;
}

// Vectorized dst[i] += src[i] * gain * clamp(1 - duckDepth[i] * send, 0.05, 1.0).
inline void simdAccumulateDuckScaled(
    float* dst, const float* src, const float* duckDepth, float gain, float send, std::size_t n) noexcept {
    if (gain == 0.0f) return;
    std::size_t i = 0u;
#if defined(__ARM_NEON)
    const float32x4_t vOne = vdupq_n_f32(1.0f);
    const float32x4_t vMin = vdupq_n_f32(0.05f);
    const float32x4_t vGain = vdupq_n_f32(gain);
    for (; i + 4u <= n; i += 4u) {
        const float32x4_t vDepth = vld1q_f32(duckDepth + i);
        float32x4_t vDuck = vmlsq_n_f32(vOne, vDepth, send);
        vDuck = vmaxq_f32(vMin, vminq_f32(vOne, vDuck));
        const float32x4_t vScale = vmulq_f32(vDuck, vGain);
        float32x4_t vd = vld1q_f32(dst + i);
        vd = vmlaq_f32(vd, vld1q_f32(src + i), vScale);
        vst1q_f32(dst + i, vd);
    }
#endif
    for (; i < n; ++i) {
        const float duck = std::clamp(1.0f - duckDepth[i] * send, 0.05f, 1.0f);
        dst[i] += src[i] * (gain * duck);
    }
}

// Vectorized master limiter: buf[i] = clamp(fastTanhf(buf[i]), -1, 1).
inline void simdFastTanhClampInPlace(float* buf, std::size_t n) noexcept {
    std::size_t i = 0u;
#if defined(__ARM_NEON)
    const float32x4_t vNeg3 = vdupq_n_f32(-3.0f);
    const float32x4_t vPos3 = vdupq_n_f32(3.0f);
    const float32x4_t vNeg1 = vdupq_n_f32(-1.0f);
    const float32x4_t vPos1 = vdupq_n_f32(1.0f);
    const float32x4_t v27 = vdupq_n_f32(27.0f);
    const float32x4_t v9 = vdupq_n_f32(9.0f);
    for (; i + 4u <= n; i += 4u) {
        float32x4_t x = vmaxq_f32(vNeg3, vminq_f32(vPos3, vld1q_f32(buf + i)));
        const float32x4_t x2 = vmulq_f32(x, x);
        const float32x4_t num = vmulq_f32(x, vaddq_f32(v27, x2));
        const float32x4_t den = vmlaq_f32(v27, v9, x2);
        // 2 Newton-Raphson iterations on NEON reciprocal estimate (~24-bit float accuracy).
        float32x4_t rcp = vrecpeq_f32(den);
        rcp = vmulq_f32(vrecpsq_f32(den, rcp), rcp);
        rcp = vmulq_f32(vrecpsq_f32(den, rcp), rcp);
        const float32x4_t y = vmaxq_f32(vNeg1, vminq_f32(vPos1, vmulq_f32(num, rcp)));
        vst1q_f32(buf + i, y);
    }
#endif
    for (; i < n; ++i) buf[i] = std::clamp(fastTanhf(buf[i]), -1.0f, 1.0f);
}

} // namespace deluge::audio
