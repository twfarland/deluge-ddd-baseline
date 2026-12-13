// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "patch.hpp"
#include <algorithm>
#include <cstdint>

namespace deluge::audio {

enum class AdsrStage : std::uint8_t { Idle = 0, Attack = 1, Decay = 2, Sustain = 3, Release = 4 };

struct AdsrState final {
    AdsrStage stage{AdsrStage::Idle};
    std::uint32_t stageFrame{0};
    float level{0.0f};
    float releaseStart{0.0f};
};

// Shared zero-allocation linear ADSR envelope state machine for Subtractive, FM, and Wavetable engines.
inline float stepAdsrEnvelope(AdsrState& st, const EnvelopeSpec& spec) noexcept {
    if (st.stage == AdsrStage::Idle) return 0.0f;
    if (st.stage == AdsrStage::Attack) {
        if (spec.attackFrames == 0u) {
            st.level = 1.0f;
            st.stage = (spec.decayFrames > 0u) ? AdsrStage::Decay : AdsrStage::Sustain;
            st.stageFrame = 0u;
        } else {
            st.level = std::clamp(
                static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.attackFrames), 0.0f, 1.0f);
            if (++st.stageFrame >= spec.attackFrames) {
                st.stage = (spec.decayFrames > 0u) ? AdsrStage::Decay : AdsrStage::Sustain;
                st.stageFrame = 0u;
            }
            return st.level;
        }
    }
    if (st.stage == AdsrStage::Decay) {
        if (spec.decayFrames == 0u) {
            st.level = spec.sustainLevel;
            st.stage = AdsrStage::Sustain;
            st.stageFrame = 0u;
        } else {
            const float frac = std::clamp(
                static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.decayFrames), 0.0f, 1.0f);
            st.level = 1.0f - (1.0f - spec.sustainLevel) * frac;
            if (++st.stageFrame >= spec.decayFrames) {
                st.stage = AdsrStage::Sustain;
                st.stageFrame = 0u;
            }
            return st.level;
        }
    }
    if (st.stage == AdsrStage::Sustain) {
        st.level = spec.sustainLevel;
        return st.level;
    }
    if (spec.releaseFrames == 0u) {
        st.level = 0.0f;
        st.stage = AdsrStage::Idle;
        return 0.0f;
    }
    const float frac = std::clamp(
        static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.releaseFrames), 0.0f, 1.0f);
    st.level = st.releaseStart * (1.0f - frac);
    if (++st.stageFrame >= spec.releaseFrames) {
        st.level = 0.0f;
        st.stage = AdsrStage::Idle;
    }
    return st.level;
}

inline void triggerAdsrRelease(AdsrState& st, const EnvelopeSpec& spec) noexcept {
    if (spec.releaseFrames == 0u || st.level <= 0.0f) {
        st.level = 0.0f;
        st.stage = AdsrStage::Idle;
        st.stageFrame = 0u;
    } else {
        st.releaseStart = st.level;
        st.stage = AdsrStage::Release;
        st.stageFrame = 0u;
    }
}

} // namespace deluge::audio
