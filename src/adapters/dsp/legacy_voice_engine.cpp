// SPDX-License-Identifier: GPL-3.0-or-later
#include "legacy_voice_engine.hpp"

// Proven legacy Deluge Q31 fixed-point arithmetic (portable host + ARM smmul/qadd).
#include "util/fixedpoint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>

namespace deluge::adapters::dsp {

namespace {

// 256-point quarter-cycle-derived Q15 sine lookup table (matches legacy 8-bit phase index + linear diff).
const std::array<std::int16_t, 257>& sineTableQ15() noexcept {
    static const std::array<std::int16_t, 257> table = [] {
        std::array<std::int16_t, 257> t{};
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        for (std::size_t i = 0; i < 256; ++i) {
            const double angle = (kTwoPi * static_cast<double>(i)) / 256.0;
            const double s = std::sin(angle) * 32767.0;
            t[i] = static_cast<std::int16_t>(std::llround(s));
        }
        t[256] = t[0];
        return t;
    }();
    return table;
}

std::uint32_t pitchToPhaseIncrement(std::int32_t midiPitch, std::uint32_t sampleRateHz) noexcept {
    // 12-TET A4 = 440 Hz at MIDI note 69.
    const double hz = 440.0 * std::pow(2.0, (static_cast<double>(midiPitch) - 69.0) / 12.0);
    const double inc = (hz / static_cast<double>(sampleRateHz)) * 4294967296.0;
    if (inc <= 1.0) {
        return 1U;
    }
    if (inc >= 2147483647.0) {
        return 2147483647U;
    }
    return static_cast<std::uint32_t>(std::llround(inc));
}

q31_t renderOscSampleQ31(audio::Waveform waveform, std::uint32_t phase) noexcept {
    switch (waveform) {
    case audio::Waveform::Sine: {
        const auto& tbl = sineTableQ15();
        const std::uint32_t idx = (phase >> 24U) & 0xFFU;
        const std::int32_t frac = static_cast<std::int32_t>((phase >> 8U) & 0xFFFFU);
        const std::int32_t v0 = static_cast<std::int32_t>(tbl[idx]);
        const std::int32_t diff = static_cast<std::int32_t>(tbl[idx + 1U]) - v0;
        // Scale Q15 + interpolated diff into Q31 (bounded to [-ONE_Q31/2, +ONE_Q31/2] headroom).
        return (v0 * 32768) + ((diff * frac) >> 1);
    }
    case audio::Waveform::Saw: {
        // Matches legacy renderCrudeSawWaveWithoutAmplitude: (int32_t)phase >> 1.
        return static_cast<q31_t>(static_cast<std::int32_t>(phase) >> 1);
    }
    case audio::Waveform::Square: {
        return (phase < 0x80000000U) ? (ONE_Q31 >> 1) : -(ONE_Q31 >> 1);
    }
    case audio::Waveform::Triangle: {
        const std::uint32_t half = phase & 0x7FFFFFFFU;
        const std::int32_t ramp = static_cast<std::int32_t>(half >> 1U);
        const std::int32_t tri = (phase < 0x80000000U)
                                     ? (ramp * 2 - (ONE_Q31 >> 1))
                                     : ((ONE_Q31 >> 1) - ramp * 2);
        return tri;
    }
    }
    return 0;
}

// Legacy-inspired 2x-oversampled Q31 State-Variable Filter (adapted from SVFilter::doSVF
// with explicit per-voice state and zero global buffers).
q31_t stepSvfQ31(q31_t input, audio::FilterKind kind, q31_t fc, q31_t q, q31_t inScale,
                 q31_t& stateLow, q31_t& stateBand) noexcept {
    if (kind == audio::FilterKind::Off) {
        return input;
    }

    const q31_t scaledIn = multiply_32x32_rshift32(inScale, input);
    q31_t low = stateLow;
    q31_t band = stateBand;
    q31_t lowAcc = 0;
    q31_t bandAcc = 0;

    for (int pass = 0; pass < 2; ++pass) {
        const q31_t bf = multiply_32x32_rshift32(band, fc);
        low = add_saturate(low, add_saturate(bf, bf));
        q31_t high = subtract_saturate(scaledIn, low);
        const q31_t bq = multiply_32x32_rshift32(band, q);
        high = subtract_saturate(high, add_saturate(bq, bq));
        const q31_t hf = multiply_32x32_rshift32(high, fc);
        band = add_saturate(band, add_saturate(hf, hf));
        // Soft clamp feedback band to prevent fixed-point runaway at high resonance.
        band = signed_saturate<31>(band);
        lowAcc = add_saturate(lowAcc, low >> 1);
        bandAcc = add_saturate(bandAcc, band >> 1);
    }

    stateLow = low;
    stateBand = band;

    return (kind == audio::FilterKind::BandPassSvf) ? bandAcc : lowAcc;
}

} // namespace

std::expected<audio::PatchDefinition, audio::PatchError> translateImportedPatch(
    const persistence::ImportedPatchSummary& summary) {
    audio::Waveform wf = audio::Waveform::Sine;
    if (summary.osc1Type.empty() || summary.osc1Type == "sine") {
        wf = audio::Waveform::Sine;
    } else if (summary.osc1Type == "saw" || summary.osc1Type == "analogSaw") {
        wf = audio::Waveform::Saw;
    } else if (summary.osc1Type == "square" || summary.osc1Type == "analogSquare") {
        wf = audio::Waveform::Square;
    } else if (summary.osc1Type == "triangle") {
        wf = audio::Waveform::Triangle;
    } else {
        return std::unexpected(audio::PatchError::UnsupportedWaveform);
    }

    // Map official 4.x fixture envelope integers into bounded positive frame counts and [0, 1] sustain.
    auto clampFrames = [](std::int32_t raw, std::uint32_t fallback) noexcept -> std::uint32_t {
        if (raw <= 0) {
            return fallback;
        }
        return static_cast<std::uint32_t>(std::min<std::int32_t>(raw, 48000));
    };

    const std::uint32_t attack = clampFrames(summary.attack, 16U);
    const std::uint32_t decay = clampFrames(summary.decay, 32U);
    const std::uint32_t release = clampFrames(summary.release, 24U);
    float sustain = 0.7f;
    if (summary.sustain > 0 && summary.sustain <= 1000) {
        sustain = static_cast<float>(summary.sustain) / 1000.0f;
    } else if (summary.sustain > 1000) {
        sustain = 1.0f;
    } else if (summary.sustain == 0) {
        sustain = 0.7f;
    }

    const audio::EnvelopeSpec env{attack, decay, sustain, release};
    const audio::FilterSpec flt{audio::FilterKind::LowPassSvf, 0.65f, 0.15f};
    return audio::PatchDefinition::create(wf, env, flt, 0.5f);
}

LegacyFixedPointVoiceEngine::LegacyFixedPointVoiceEngine(
    core::SampleRate rate,
    audio::PatchDefinition patch,
    core::SampleFrame origin,
    std::size_t maxVoices)
    : rate_(rate),
      patch_(patch),
      cursor_(origin),
      maxVoices_(maxVoices),
      masterGainQ31_(q31_from_float(patch.masterGain())),
      sustainQ31_(q31_from_float(patch.envelope().sustainLevel)),
      svfFcQ31_(q31_from_float(0.05f + 0.40f * patch.filter().cutoffNormalized)),
      svfQQ31_(q31_from_float(1.0f - 0.85f * patch.filter().resonanceNormalized)),
      svfInQ31_(q31_from_float(0.5f + 0.5f * (1.0f - 0.85f * patch.filter().resonanceNormalized))),
      voices_(maxVoices),
      stagedVoices_(maxVoices) {}

std::expected<LegacyFixedPointVoiceEngine, audio::EngineError> LegacyFixedPointVoiceEngine::create(
    core::SampleRate rate,
    audio::PatchDefinition patch,
    core::SampleFrame origin,
    std::size_t maxVoices) {
    if (rate.value() == 0U) {
        return std::unexpected(audio::EngineError::InvalidSampleRate);
    }
    if (maxVoices == 0U) {
        return std::unexpected(audio::EngineError::InvalidCapacity);
    }
    return LegacyFixedPointVoiceEngine(rate, patch, origin, maxVoices);
}

void LegacyFixedPointVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    for (auto& slot : voices_) {
        slot.active = false;
        slot.stage = EnvStage::Idle;
        slot.envQ31 = 0;
        slot.svfLow = 0;
        slot.svfBand = 0;
    }
}

std::size_t LegacyFixedPointVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& slot : voices_) {
        if (slot.active) {
            ++count;
        }
    }
    return count;
}

bool LegacyFixedPointVoiceEngine::sameIdentity(const VoiceSlot& slot, const core::SampleEvent& ev) noexcept {
    return slot.active && slot.identity == ev.identity;
}

std::expected<void, audio::EngineError> LegacyFixedPointVoiceEngine::applyEvent(
    std::vector<VoiceSlot>& slots, const core::SampleEvent& ev) const noexcept {
    if (ev.kind == core::EventKind::On) {
        std::size_t freeIdx = slots.size();
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (sameIdentity(slots[i], ev)) {
                return std::unexpected(audio::EngineError::DuplicateVoiceIdentity);
            }
            if (!slots[i].active && freeIdx == slots.size()) {
                freeIdx = i;
            }
        }
        if (freeIdx == slots.size()) {
            return std::unexpected(audio::EngineError::VoiceCapacityExceeded);
        }
        VoiceSlot& slot = slots[freeIdx];
        slot.active = true;
        slot.identity = ev.identity;
        slot.pitch = ev.pitch.value();
        slot.velocityQ31 = q31_from_float(static_cast<float>(ev.velocity.value()) / 127.0f);
        slot.phase = 0U;
        slot.phaseIncrement = pitchToPhaseIncrement(slot.pitch, rate_.value());
        slot.svfLow = 0;
        slot.svfBand = 0;
        slot.stageFrame = 0U;
        if (patch_.envelope().attackFrames == 0U) {
            slot.envQ31 = ONE_Q31;
            slot.stage = (patch_.envelope().decayFrames == 0U) ? EnvStage::Sustain : EnvStage::Decay;
            if (slot.stage == EnvStage::Sustain) {
                slot.envQ31 = sustainQ31_;
            }
        } else {
            slot.envQ31 = 0;
            slot.stage = EnvStage::Attack;
        }
        return {};
    }

    // EventKind::Off
    for (auto& slot : slots) {
        if (sameIdentity(slot, ev)) {
            if (slot.stage == EnvStage::Release) {
                return std::unexpected(audio::EngineError::DuplicateVoiceOff);
            }
            if (patch_.envelope().releaseFrames == 0U) {
                slot.active = false;
                slot.stage = EnvStage::Idle;
                slot.envQ31 = 0;
            } else {
                slot.stage = EnvStage::Release;
                slot.releaseStartQ31 = slot.envQ31;
                slot.stageFrame = 0U;
            }
            return {};
        }
    }
    return std::unexpected(audio::EngineError::MissingVoiceIdentity);
}

std::int32_t LegacyFixedPointVoiceEngine::renderSingleFrame(std::vector<VoiceSlot>& slots) const noexcept {
    q31_t mix = 0;
    const auto& env = patch_.envelope();
    const auto& flt = patch_.filter();

    for (auto& slot : slots) {
        if (!slot.active) {
            continue;
        }

        // Advance Q31 ADSR envelope.
        switch (slot.stage) {
        case EnvStage::Idle:
            slot.active = false;
            continue;
        case EnvStage::Attack: {
            ++slot.stageFrame;
            if (slot.stageFrame >= env.attackFrames) {
                slot.envQ31 = ONE_Q31;
                slot.stageFrame = 0U;
                if (env.decayFrames == 0U) {
                    slot.envQ31 = sustainQ31_;
                    slot.stage = EnvStage::Sustain;
                } else {
                    slot.stage = EnvStage::Decay;
                }
            } else {
                const std::int64_t num = static_cast<std::int64_t>(ONE_Q31) * slot.stageFrame;
                slot.envQ31 = static_cast<q31_t>(num / env.attackFrames);
            }
            break;
        }
        case EnvStage::Decay: {
            ++slot.stageFrame;
            if (slot.stageFrame >= env.decayFrames) {
                slot.envQ31 = sustainQ31_;
                slot.stageFrame = 0U;
                slot.stage = EnvStage::Sustain;
            } else {
                const std::int64_t delta = static_cast<std::int64_t>(ONE_Q31) - sustainQ31_;
                const std::int64_t drop = (delta * slot.stageFrame) / env.decayFrames;
                slot.envQ31 = static_cast<q31_t>(static_cast<std::int64_t>(ONE_Q31) - drop);
            }
            break;
        }
        case EnvStage::Sustain:
            slot.envQ31 = sustainQ31_;
            break;
        case EnvStage::Release: {
            ++slot.stageFrame;
            if (slot.stageFrame >= env.releaseFrames) {
                slot.envQ31 = 0;
                slot.stage = EnvStage::Idle;
                slot.active = false;
                continue;
            }
            const std::uint32_t rem = env.releaseFrames - slot.stageFrame;
            const std::int64_t num = static_cast<std::int64_t>(slot.releaseStartQ31) * rem;
            slot.envQ31 = static_cast<q31_t>(num / env.releaseFrames);
            break;
        }
        }

        // Render legacy Q31 oscillator + Q31 SVF + Q31 envelope/velocity/gain scaling.
        const q31_t osc = renderOscSampleQ31(patch_.waveform(), slot.phase);
        slot.phase += slot.phaseIncrement;

        const q31_t filtered = stepSvfQ31(osc, flt.kind, svfFcQ31_, svfQQ31_, svfInQ31_,
                                          slot.svfLow, slot.svfBand);
        const q31_t s1 = multiply_32x32_rshift32_rounded(filtered, slot.envQ31);
        const q31_t shaped = add_saturate(s1, s1);
        const q31_t s2 = multiply_32x32_rshift32_rounded(shaped, slot.velocityQ31);
        const q31_t velScaled = add_saturate(s2, s2);
        const q31_t s3 = multiply_32x32_rshift32_rounded(velScaled, masterGainQ31_);
        const q31_t voiceOut = add_saturate(s3, s3);
        mix = add_saturate(mix, voiceOut);
    }

    return mix;
}

std::expected<audio::RenderBlockResult, audio::EngineError> LegacyFixedPointVoiceEngine::renderBlockQ31(
    core::SampleFrame begin,
    core::SampleFrame end,
    std::span<const core::SampleEvent> events,
    std::span<std::int32_t> q31Out) {
    if (end.value() < begin.value()) {
        return std::unexpected(audio::EngineError::InvalidRange);
    }
    if (begin != cursor_) {
        return std::unexpected(audio::EngineError::NonContiguousBegin);
    }
    const std::uint64_t frameCount64 = end.value() - begin.value();
    if (frameCount64 > q31Out.size()) {
        return std::unexpected(audio::EngineError::BufferTooSmall);
    }

    // Validate event ordering and bounds before touching output or state.
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].frame.value() < begin.value() || events[i].frame.value() >= end.value()) {
            return std::unexpected(audio::EngineError::EventOutOfRange);
        }
        if (i > 0 && events[i].frame.value() < events[i - 1].frame.value()) {
            return std::unexpected(audio::EngineError::UnorderedEvents);
        }
    }

    // Stage into pre-allocated buffer (0 allocations) so any error leaves `voices_` unchanged.
    std::copy(voices_.begin(), voices_.end(), stagedVoices_.begin());

    std::size_t evIdx = 0;
    const std::size_t frameCount = static_cast<std::size_t>(frameCount64);
    for (std::size_t f = 0; f < frameCount; ++f) {
        const std::uint64_t absFrame = begin.value() + f;
        while (evIdx < events.size() && events[evIdx].frame.value() == absFrame) {
            auto applied = applyEvent(stagedVoices_, events[evIdx]);
            if (!applied) {
                return std::unexpected(applied.error());
            }
            ++evIdx;
        }
        q31Out[f] = renderSingleFrame(stagedVoices_);
    }

    // Commit atomically (0 allocations: swap pre-allocated equal-capacity vectors).
    voices_.swap(stagedVoices_);
    cursor_ = end;

    return audio::RenderBlockResult{frameCount, activeVoiceCount()};
}

std::expected<audio::RenderBlockResult, audio::EngineError> LegacyFixedPointVoiceEngine::renderBlock(
    core::SampleFrame begin,
    core::SampleFrame end,
    std::span<const core::SampleEvent> events,
    std::span<float> monoOut) {
    if (end.value() < begin.value()) {
        return std::unexpected(audio::EngineError::InvalidRange);
    }
    if (begin != cursor_) {
        return std::unexpected(audio::EngineError::NonContiguousBegin);
    }
    const std::uint64_t frameCount64 = end.value() - begin.value();
    if (frameCount64 > monoOut.size()) {
        return std::unexpected(audio::EngineError::BufferTooSmall);
    }

    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].frame.value() < begin.value() || events[i].frame.value() >= end.value()) {
            return std::unexpected(audio::EngineError::EventOutOfRange);
        }
        if (i > 0 && events[i].frame.value() < events[i - 1].frame.value()) {
            return std::unexpected(audio::EngineError::UnorderedEvents);
        }
    }

    std::copy(voices_.begin(), voices_.end(), stagedVoices_.begin());

    std::size_t evIdx = 0;
    const std::size_t frameCount = static_cast<std::size_t>(frameCount64);
    for (std::size_t f = 0; f < frameCount; ++f) {
        const std::uint64_t absFrame = begin.value() + f;
        while (evIdx < events.size() && events[evIdx].frame.value() == absFrame) {
            auto applied = applyEvent(stagedVoices_, events[evIdx]);
            if (!applied) {
                return std::unexpected(applied.error());
            }
            ++evIdx;
        }
        monoOut[f] = q31_to_float(renderSingleFrame(stagedVoices_));
    }

    voices_.swap(stagedVoices_);
    cursor_ = end;

    return audio::RenderBlockResult{frameCount, activeVoiceCount()};
}

} // namespace deluge::adapters::dsp
