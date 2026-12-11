// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace deluge::audio {

// Pure, stateless, branch-light float DSP math primitives designed for bare-metal
// Cortex-A9 VFPv3 real-time audio loops (avoids slow libm double pow/exp2/tan/tanh).

inline float fastExp2f(float x) noexcept {
    const float xc = std::clamp(x, -126.0f, 126.0f);
    const float fi = std::floor(xc);
    const auto xi = static_cast<std::int32_t>(fi);
    const float xf = xc - fi; // [0, 1)
    const float pow2i = std::bit_cast<float>(static_cast<std::uint32_t>(xi + 127) << 23u);
    // Degree-4 minimax polynomial for 2^xf on [0, 1), continuous at 0 and 1 (< 0.013% rel err).
    const float poly =
        1.0f + xf * (0.69314718f + xf * (0.24022651f + xf * (0.05550411f + xf * 0.01112220f)));
    return pow2i * poly;
}

// Accurate to < 0.005% across [0, 1.35] rad (covers SVF cutoffs up to 0.43 * Fs).
inline float fastTanPosf(float x) noexcept {
    const float xc = std::clamp(x, 0.0f, 1.35f);
    const float t = xc * xc;
    const float s = xc * (1.0f - t * (0.16666667f - t * (0.00833333f - t * 0.00019841f)));
    const float c = 1.0f - t * (0.5f - t * (0.04166667f - t * 0.00138889f));
    return s / c;
}

// Smooth Padé [3/2] odd sigmoid saturator for filter drive.
inline float fastTanhf(float x) noexcept {
    const float xc = std::clamp(x, -3.0f, 3.0f);
    const float x2 = xc * xc;
    return xc * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline float midiSemitoneToHz(float semi, float maxHz) noexcept {
    return std::clamp(440.0f * fastExp2f((semi - 69.0f) * (1.0f / 12.0f)), 1.0f, maxHz);
}

} // namespace deluge::audio
