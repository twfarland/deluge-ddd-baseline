// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fast_dsp_math.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>

namespace deluge::audio {

// Official Deluge 4.1.4 signed int32_t parameter curves (derived from archive/legacy-reference
// functions.cpp & lookuptables.cpp; pure zero-global, zero-libm arithmetic).

inline float officialLinear01(std::int32_t raw) noexcept {
    const double n = (static_cast<double>(raw) + 2147483648.0) / 4294967295.0;
    return std::clamp(static_cast<float>(n), 0.0f, 1.0f);
}

// Official getFinalParameterValueVolume: quadratic curve over [0..1] (0x80000000 -> 0, 0x00000000 -> 0.25, 0x7FFFFFFF -> 1).
inline float officialVolumeGain(std::int32_t raw) noexcept {
    const float u = officialLinear01(raw);
    return u * u;
}

// Official getFinalParameterValueHybrid: bipolar [-1..+1] (0x00000000 -> 0.0).
inline float officialHybridSigned(std::int32_t raw) noexcept {
    return std::clamp(static_cast<float>(static_cast<double>(raw) / 2147483648.0), -1.0f, 1.0f);
}

// Official patchCable amount: 0x20000000 (536870912) = +1.0, clamped [-2.0..+2.0].
inline float officialCableDepth(std::int32_t raw) noexcept {
    return std::clamp(static_cast<float>(static_cast<double>(raw) / 536870912.0), -2.0f, 2.0f);
}

// Official ENV_ATTACK (attackRateTable[0..50] = 262144..64 -> 0.7ms..2.97s at 44.1kHz).
inline std::uint32_t officialAttackFrames(std::int32_t raw, float sampleRate) noexcept {
    const float u = officialLinear01(raw);
    const float frames = 2048.0f * fastExp2f((u - 0.5f) * 12.0f) * (sampleRate / 44100.0f);
    return static_cast<std::uint32_t>(std::clamp(frames, 16.0f, sampleRate * 3.2f));
}

// Official curved attack response (2147483647 - getDecay4(pos, 23)): fast musical rise.
inline float officialCurvedAttack(float linear01) noexcept {
    const float inv = 1.0f - std::clamp(linear01, 0.0f, 1.0f);
    return 1.0f - inv * inv * inv;
}

// Official ENV_DECAY / ENV_RELEASE (matching releaseRateTable64): ~2.5ms..~10s.
inline std::uint32_t officialDecayReleaseFrames(std::int32_t raw, bool isDecay, float sampleRate) noexcept {
    const float u = officialLinear01(raw);
    const float base = isDecay ? 180.0f : 110.0f;
    const float frames = base * fastExp2f(u * 11.2f) * (sampleRate / 44100.0f);
    return static_cast<std::uint32_t>(std::clamp(frames, 16.0f, sampleRate * 12.0f));
}

// Official LFO rate: 0x80000000 -> 0.05Hz, 0x00000000 -> 2.5Hz, 0x7FFFFFFF -> ~40Hz.
inline float officialLfoHz(std::int32_t raw) noexcept {
    const float u = officialLinear01(raw);
    return std::clamp(2.5f * fastExp2f((u - 0.5f) * 9.0f), 0.05f, 40.0f);
}

// Official FM modulator index: quadratic scaling of LOCAL_MODULATOR_x_VOLUME.
inline float officialFmModIndex(std::int32_t raw) noexcept {
    const float g = officialVolumeGain(raw);
    return std::clamp(g * 6.0f, 0.0f, 8.0f);
}

// Official FM feedback amount (0x80000000 -> 0.0, 0x7FFFFFFF -> ~1.5).
inline float officialFmFeedback(std::int32_t raw) noexcept {
    return std::clamp(officialVolumeGain(raw) * 1.5f, 0.0f, 1.8f);
}

// Official delay time in frames (synced via syncLevel 1..12, or unsynced via delayRate).
inline std::size_t officialDelayFrames(
    std::optional<std::int32_t> rawRate,
    std::uint8_t syncLevel,
    std::uint16_t bpm,
    float sampleRate,
    std::size_t maxFrames) noexcept {
    const float safeBpm = std::clamp(static_cast<float>(bpm), 20.0f, 300.0f);
    float frames = sampleRate * 0.25f;
    if (syncLevel >= 1u && syncLevel <= 12u) {
        const float quarterFrames = (sampleRate * 60.0f) / safeBpm;
        // Official Deluge syncLevel: 5 = 1/4, 6 = 1/8, 7 = 1/16, 4 = 1/2, 3 = 1 bar
        frames = quarterFrames * fastExp2f(5.0f - static_cast<float>(syncLevel));
    } else if (rawRate) {
        const float u = officialLinear01(*rawRate);
        frames = (sampleRate * 0.25f) * fastExp2f((0.5f - u) * 6.0f);
    }
    const float maxF = static_cast<float>(std::max<std::size_t>(16u, maxFrames > 1u ? maxFrames - 1u : 1u));
    return static_cast<std::size_t>(std::clamp(frames, 16.0f, maxF));
}

// Zero-libm PolyBLEP residual for anti-aliased analogSaw / analogSquare oscillators.
inline float polyBlep(double phase01, double dt) noexcept {
    if (dt <= 0.0 || dt >= 0.5) return 0.0f;
    if (phase01 < dt) {
        const double t = phase01 / dt;
        return static_cast<float>(t + t - t * t - 1.0);
    }
    if (phase01 > 1.0 - dt) {
        const double t = (phase01 - 1.0) / dt;
        return static_cast<float>(t * t + t + t + 1.0);
    }
    return 0.0f;
}

} // namespace deluge::audio
