// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "official_q31_math.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace deluge::audio::official {

// --- 1. Official Deluge 4-Stage Curved Exponential Envelope (envelope.cpp) ---

enum class OfficialEnvStage : std::uint8_t { Attack = 0, Decay = 1, Sustain = 2, Release = 3, Off = 4 };

struct OfficialEnvelope final {
    OfficialEnvStage stage{OfficialEnvStage::Off};
    std::uint32_t pos{0};
    q31_t lastValue{0};
    q31_t releaseStartValue{0};

    void noteOn() noexcept {
        stage = OfficialEnvStage::Attack;
        pos = 0u;
        lastValue = 0;
    }

    void noteOff() noexcept {
        if (stage == OfficialEnvStage::Off || stage == OfficialEnvStage::Release) return;
        stage = OfficialEnvStage::Release;
        pos = 0u;
        releaseStartValue = lastValue;
    }

    // Evaluates `numSamples` of envelope advancement; returns Q31 value in [0..kOneQ31].
    q31_t render(std::uint32_t numSamples, std::uint32_t attackRate, std::uint32_t decayRate,
                 q31_t sustainQ31, std::uint32_t releaseRate) noexcept;
};

// --- 2. Official Deluge BasicFilterComponent (ladder_components.h) ---

struct BasicFilterComponent final {
    q31_t memory{0};
    void reset() noexcept { memory = 0; }
    q31_t doFilter(q31_t input, q31_t moveability) noexcept {
        const q31_t a = mul32x32Rshift32Rounded(input - memory, moveability) << 1;
        const q31_t b = addSaturate(a, memory);
        memory = addSaturate(b, a);
        return b;
    }
    q31_t doAPF(q31_t input, q31_t moveability) noexcept {
        const q31_t a = mul32x32Rshift32Rounded(input - memory, moveability) << 1;
        const q31_t b = addSaturate(a, memory);
        memory = addSaturate(a, b);
        return addSaturate(lshiftAndSaturate<1>(b), -input);
    }
    q31_t getFeedbackOutput(q31_t feedbackAmount) const noexcept {
        return lshiftAndSaturate<2>(mul32x32Rshift32Rounded(memory, feedbackAmount));
    }
    q31_t getFeedbackOutputNoShift(q31_t feedbackAmount) const noexcept {
        return mul32x32Rshift32Rounded(memory, feedbackAmount);
    }
};

// --- 3. Official Deluge Transistor Ladder LPF (12dB / 24dB / 24dB Drive) ---

enum class OfficialLpfMode : std::uint8_t {
    Off = 0,
    Transistor12dB = 1,
    Transistor24dB = 2,
    Transistor24dBDrive = 3
};

class OfficialLpLadder final {
public:
    void reset() noexcept;
    // Returns Official resonance gain compensation multiplier (lpladder.cpp filterGain).
    float setConfig(q31_t lpfFrequency, q31_t lpfResonance, OfficialLpfMode mode) noexcept;
    q31_t processSample(q31_t input, std::uint32_t& noiseRng) noexcept;

private:
    q31_t scaleInput(q31_t input, q31_t feedbacksSum) const noexcept;
    q31_t do12dB(q31_t input, q31_t noisyM) noexcept;
    q31_t do24dB(q31_t input, q31_t noisyM) noexcept;
    q31_t doDrive(q31_t input, q31_t noisyM) noexcept;

    OfficialLpfMode mode_{OfficialLpfMode::Transistor24dB};
    q31_t tannedFrequency_{0};
    q31_t divideBy1PlusTan_{kOneQ31};
    q31_t moveability_{4317840};
    q31_t processedResonance_{0};
    q31_t divideByTotal_{kOneQ31};
    q31_t lpf1Fb_{0}, lpf2Fb_{0}, lpf3Fb_{0};
    q31_t noiseLast_{0};
    BasicFilterComponent s1_{}, s2_{}, s3_{}, s4_{};
};

// --- 4. Official Deluge HP Ladder Filter (hpladder.cpp) ---

class OfficialHpLadder final {
public:
    void reset() noexcept;
    // Returns Official HPF high-resonance volume trim multiplier (hpladder.cpp filterGain).
    float setConfig(q31_t hpfFrequency, q31_t hpfResonance) noexcept;
    q31_t processSample(q31_t input) noexcept;

private:
    q31_t fc_{0};
    q31_t hpfProcessedRes_{134217728};
    q31_t hpfDivideByRes_{kOneQ31};
    q31_t hpfHPF3Fb_{0};
    q31_t hpfLPF1Fb_{0};
    q31_t divideByTotal_{kOneQ31};
    BasicFilterComponent hpf1_{}, hpf3_{}, lpf1_{};
};

// --- 5. Official Deluge Patcher (Exact Multiplicative Linear & Additive Exp Cables) ---

enum class OfficialPatchSource : std::uint8_t {
    Env1 = 0,
    Env2 = 1,
    Lfo1 = 2,
    Lfo2 = 3,
    Velocity = 4,
    Note = 5,
    Aftertouch = 6,
    YSlide = 7,
    Compressor = 8,
    Count
};

inline constexpr std::size_t kOfficialSourceCount = static_cast<std::size_t>(OfficialPatchSource::Count);
inline constexpr std::size_t kMaxOfficialCables = 24;

struct OfficialPatchCable final {
    OfficialPatchSource source{OfficialPatchSource::Velocity};
    OfficialParamId destination{OfficialParamId::Volume};
    q31_t amount{0};
};

struct OfficialPatchState final {
    std::array<q31_t, kOfficialParamCount> presetValues{};
    std::array<OfficialPatchCable, kMaxOfficialCables> cables{};
    std::size_t cableCount{0};

    OfficialPatchState() noexcept;
    void setDefaultOfficialPreset() noexcept;
    void addCable(OfficialPatchSource src, OfficialParamId dst, q31_t amount) noexcept;
};

void evaluateOfficialPatcher(
    const OfficialPatchState& state,
    const std::array<q31_t, kOfficialSourceCount>& sources,
    std::array<q31_t, kOfficialParamCount>& outFinalValues) noexcept;

} // namespace deluge::audio::official
