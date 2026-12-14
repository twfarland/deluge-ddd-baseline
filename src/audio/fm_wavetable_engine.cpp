// SPDX-License-Identifier: GPL-3.0-or-later
#include "fm_wavetable_engine.hpp"
#include "fast_dsp_math.hpp"
#include "official_param_curves.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

bool validEnv(const EnvelopeSpec& e) noexcept {
    return std::isfinite(e.sustainLevel) && e.sustainLevel >= 0.0f && e.sustainLevel <= 1.0f;
}

bool validMod(const FmModulatorSpec& m) noexcept {
    return std::isfinite(m.ratio) && m.ratio >= 0.03125f && m.ratio <= 32.0f &&
           std::isfinite(m.index) && m.index >= 0.0f && m.index <= 8.0f &&
           std::isfinite(m.feedback) && m.feedback >= 0.0f && m.feedback <= 1.8f &&
           validEnv(m.env);
}

} // namespace

std::expected<OriginalFmPatch, FmWavetableError> OriginalFmPatch::create(
    const OriginalFmPatchSpec& spec) {
    if (!std::isfinite(spec.carrierFeedback) || spec.carrierFeedback < 0.0f || spec.carrierFeedback > 1.8f ||
        !std::isfinite(spec.carrier2Feedback) || spec.carrier2Feedback < 0.0f || spec.carrier2Feedback > 1.8f ||
        !validEnv(spec.ampEnv) || !validMod(spec.mod1) || !validMod(spec.mod2) ||
        !std::isfinite(spec.pan) || spec.pan < -1.0f || spec.pan > 1.0f ||
        !std::isfinite(spec.masterGain) || spec.masterGain < 0.0f || spec.masterGain > 1.0f ||
        !std::isfinite(spec.lpfCutoffNormalized) || spec.lpfCutoffNormalized < 0.0f || spec.lpfCutoffNormalized > 1.0f) {
        return std::unexpected(FmWavetableError::InvalidParameter);
    }
    return OriginalFmPatch(spec);
}

OriginalFmVoiceEngine::OriginalFmVoiceEngine(
    core::SampleRate sr, OriginalFmPatch patch, std::size_t maxVoices, core::SampleFrame origin)
    : sampleRate_(sr), patch_(patch), cursor_(origin), voices_(maxVoices), backupVoices_(maxVoices) {}

std::expected<OriginalFmVoiceEngine, EngineError> OriginalFmVoiceEngine::create(
    core::SampleRate sampleRate, OriginalFmPatch patch, std::size_t maxVoices, core::SampleFrame origin) {
    if (sampleRate.value() == 0u) return std::unexpected(EngineError::InvalidSampleRate);
    if (maxVoices == 0u) return std::unexpected(EngineError::InvalidCapacity);
    return OriginalFmVoiceEngine(sampleRate, patch, maxVoices, origin);
}

void OriginalFmVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    lfo1Phase_ = 0.0;
    for (auto& v : voices_) v = VoiceSlot{};
}

void OriginalFmVoiceEngine::setLiveModulatorIndex(float mod1Index, float mod2Index) noexcept {
    if (!std::isfinite(mod1Index) || !std::isfinite(mod2Index)) return;
    OriginalFmPatchSpec updated = patch_.spec();
    updated.mod1.index = std::clamp(mod1Index, 0.0f, 8.0f);
    updated.mod2.index = std::clamp(mod2Index, 0.0f, 8.0f);
    if (auto p = OriginalFmPatch::create(updated)) patch_ = *p;
}

void OriginalFmVoiceEngine::setLiveFilter(float cutoffNormalized, float resonanceNormalized) noexcept {
    if (!std::isfinite(cutoffNormalized) || !std::isfinite(resonanceNormalized)) return;
    OriginalFmPatchSpec updated = patch_.spec();
    updated.lpfCutoffNormalized = std::clamp(cutoffNormalized, 0.02f, 1.0f);
    updated.lpfResonanceNormalized = std::clamp(resonanceNormalized, 0.0f, 0.92f);
    if (auto p = OriginalFmPatch::create(updated)) patch_ = *p;
}

std::size_t OriginalFmVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

std::expected<void, EngineError> OriginalFmVoiceEngine::applyEvent(const core::SampleEvent& ev) noexcept {
    if (ev.kind == core::EventKind::On) {
        auto slotIdx = selectVoiceSlot(
            std::span<const VoiceSlot>{voices_}, ev.identity, allocPolicy_,
            [](const VoiceSlot& s) noexcept { return s.ampEnv.stage == EnvStage::Release; });
        if (!slotIdx) return std::unexpected(slotIdx.error());
        auto& v = voices_[*slotIdx];
        v = VoiceSlot{};
        v.active = true;
        v.identity = ev.identity;
        v.pitch = ev.pitch;
        v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
        v.ampEnv.stage = EnvStage::Attack;
        v.mod1Env.stage = EnvStage::Attack;
        v.mod2Env.stage = EnvStage::Attack;
        return {};
    }
    const auto& spec = patch_.spec();
    for (auto& v : voices_) {
        if (v.active && v.identity == ev.identity) {
            if (v.ampEnv.stage == EnvStage::Release) return std::unexpected(EngineError::DuplicateVoiceOff);
            triggerAdsrRelease(v.ampEnv, spec.ampEnv);
            triggerAdsrRelease(v.mod1Env, spec.mod1.env);
            triggerAdsrRelease(v.mod2Env, spec.mod2.env);
            if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
            return {};
        }
    }
    if (allocPolicy_ == VoiceAllocationPolicy::StealOldest) return {};
    return std::unexpected(EngineError::MissingVoiceIdentity);
}

float OriginalFmVoiceEngine::stepVoiceSample(VoiceSlot& v, float maxHz, double invSr, float lfo1Val) noexcept {
    const auto& spec = patch_.spec();
    const bool ampInAttack = (v.ampEnv.stage == EnvStage::Attack);
    const float ampRaw = stepAdsrEnvelope(v.ampEnv, spec.ampEnv);
    const float amp = (spec.curvedAttack && ampInAttack) ? officialCurvedAttack(ampRaw) : ampRaw;
    const float m1Env = stepAdsrEnvelope(v.mod1Env, spec.mod1.env);
    const float m2Env = stepAdsrEnvelope(v.mod2Env, spec.mod2.env);

    const float baseSemi = static_cast<float>(v.pitch.value()) + lfo1Val * spec.lfo1ToPitchSemi;
    const float c1Hz = midiSemitoneToHz(
        baseSemi + static_cast<float>(spec.carrier1Transpose) + spec.carrier1DetuneCents * 0.01f, maxHz);
    const float c2Hz = (spec.carrier2Level > 0.001f)
        ? midiSemitoneToHz(baseSemi + static_cast<float>(spec.carrier2Transpose) + spec.carrier2DetuneCents * 0.01f, maxHz)
        : c1Hz;
    const float baseHz = midiSemitoneToHz(baseSemi, maxHz);

    const float m2Idx = std::clamp(spec.mod2.index + m2Env * spec.env2ToMod2Index, 0.0f, 8.0f);
    const float m2Fb = std::clamp(spec.mod2.feedback + m2Env * spec.env2ToMod2Feedback, 0.0f, 1.8f);
    const float m2Phase = static_cast<float>(kTwoPi * v.mod2Phase) + m2Fb * v.mod2Prev;
    const float m2Out = fastSinRadf(m2Phase) * m2Idx * (spec.env2ToMod2Index > 0.001f ? 1.0f : m2Env);
    v.mod2Prev = m2Out;

    const float m1Idx = std::clamp(spec.mod1.index + m1Env * spec.env2ToMod1Index + lfo1Val * spec.lfo1ToMod1Index, 0.0f, 8.0f);
    float m1Phase = static_cast<float>(kTwoPi * v.mod1Phase) + spec.mod1.feedback * v.mod1Prev;
    if (spec.mod2ToMod1) m1Phase += m2Out;
    const float m1Out = fastSinRadf(m1Phase) * m1Idx * (spec.env2ToMod1Index > 0.001f ? 1.0f : m1Env);
    v.mod1Prev = m1Out;

    const float c1Fb = std::clamp(spec.carrierFeedback + amp * spec.env1ToCarrier1Feedback, 0.0f, 1.8f);
    const float modSum = spec.mod2ToMod1 ? m1Out : (m1Out + m2Out);
    float c1Out = fastSinRadf(static_cast<float>(kTwoPi * v.carrierPhase) + c1Fb * v.carrierPrev + modSum);
    v.carrierPrev = c1Out;
    if (spec.unisonNum >= 2u && spec.unisonDetuneCents > 0.5f) {
        const float detHz = std::clamp(c1Hz * fastExp2f(spec.unisonDetuneCents / 1200.0f), 1.0f, maxHz);
        c1Out = 0.65f * c1Out + 0.55f * fastSinRadf(static_cast<float>(kTwoPi * v.carrierDetPhase) + modSum);
        v.carrierDetPhase = wrapPhase01d(v.carrierDetPhase + static_cast<double>(detHz) * invSr);
    }
    float sig = c1Out * spec.carrier1Level;
    if (spec.carrier2Level > 0.001f) {
        const float c2Out = fastSinRadf(static_cast<float>(kTwoPi * v.carrier2Phase) + spec.carrier2Feedback * v.carrier2Prev + modSum);
        v.carrier2Prev = c2Out;
        sig += c2Out * spec.carrier2Level;
        v.carrier2Phase = wrapPhase01d(v.carrier2Phase + static_cast<double>(c2Hz) * invSr);
    }
    if (spec.lpfCutoffNormalized < 0.99f) {
        const float cutHz = std::clamp(22.0f * fastExp2f(spec.lpfCutoffNormalized * 9.8f), 22.0f, maxHz);
        const float g = std::clamp(static_cast<float>(3.14159265) * cutHz * static_cast<float>(invSr), 0.001f, 0.85f);
        const float a = g / (1.0f + g);
        v.lpfState1 += a * (sig - v.lpfState1);
        v.lpfState2 += a * (v.lpfState1 - v.lpfState2);
        sig = v.lpfState2;
    }

    v.carrierPhase = wrapPhase01d(v.carrierPhase + static_cast<double>(c1Hz) * invSr);
    v.mod1Phase = wrapPhase01d(v.mod1Phase + static_cast<double>(std::clamp(baseHz * spec.mod1.ratio, 1.0f, maxHz)) * invSr);
    v.mod2Phase = wrapPhase01d(v.mod2Phase + static_cast<double>(std::clamp(baseHz * spec.mod2.ratio, 1.0f, maxHz)) * invSr);

    if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
    const float velScale = spec.curvedAttack ? (0.40f + 0.85f * v.velocityNorm) : v.velocityNorm;
    return sig * amp * velScale;
}

std::expected<RenderBlockResult, EngineError> OriginalFmVoiceEngine::renderStereoBlock(
    core::SampleFrame begin, core::SampleFrame end,
    std::span<const core::SampleEvent> events, StereoBufferView stereoOut) {
    auto validated = validateStereoRenderWindow(
        begin, end, cursor_, events, stereoOut.left.size(), stereoOut.right.size());
    if (!validated) return std::unexpected(validated.error());
    const std::size_t frameCount = *validated;
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
    };

    const auto& spec = patch_.spec();
    const double sr = static_cast<double>(sampleRate_.value());
    const double invSr = 1.0 / sr;
    const float maxHz = static_cast<float>(sr * 0.45);
    const float gainL = equalPowerPanL(spec.pan);
    const float gainR = equalPowerPanR(spec.pan);
    std::size_t evIdx = 0;

    for (std::size_t s = 0; s < frameCount; ++s) {
        const std::uint64_t curFrame = begin.value() + s;
        while (evIdx < events.size() && events[evIdx].frame.value() == curFrame) {
            if (auto res = applyEvent(events[evIdx++]); !res) {
                restore();
                return std::unexpected(res.error());
            }
        }
        const float lfo1Val = fastSin2Pif(static_cast<float>(lfo1Phase_));
        lfo1Phase_ = wrapPhase01d(lfo1Phase_ + static_cast<double>(spec.lfo1RateHz) * invSr);
        float mix = 0.0f;
        for (auto& v : voices_) {
            if (v.active) mix += stepVoiceSample(v, maxHz, invSr, lfo1Val);
        }
        const float scaled = mix * spec.masterGain;
        stereoOut.left[s] = std::clamp(scaled * gainL, -1.0f, 1.0f);
        stereoOut.right[s] = std::clamp(scaled * gainR, -1.0f, 1.0f);
    }

    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

std::expected<WavetableAsset, FmWavetableError> WavetableAsset::create(
    std::size_t frameCount, std::size_t tableSize, std::span<const float> samples) {
    if (frameCount == 0u || tableSize < 16u || frameCount > SIZE_MAX / tableSize ||
        samples.size() != frameCount * tableSize) {
        return std::unexpected(FmWavetableError::InvalidWavetableDimensions);
    }
    for (float s : samples) {
        if (!std::isfinite(s) || s < -1.0f || s > 1.0f) {
            return std::unexpected(FmWavetableError::InvalidWavetableSample);
        }
    }
    return WavetableAsset(frameCount, tableSize, std::vector<float>(samples.begin(), samples.end()));
}

float WavetableAsset::sampleBilinear(double phase01, float morph01) const noexcept {
    const double wrapped = wrapPhase01d(phase01);
    const double pos = wrapped * static_cast<double>(tableSize_);
    const std::size_t i0 = std::min<std::size_t>(static_cast<std::size_t>(pos), tableSize_ - 1u);
    const std::size_t i1 = (i0 + 1u >= tableSize_) ? 0u : (i0 + 1u);
    const float fracS = static_cast<float>(pos - static_cast<double>(i0));

    const float clampedMorph = std::clamp(morph01, 0.0f, 1.0f);
    const float fPos = clampedMorph * static_cast<float>(frameCount_ - 1u);
    const std::size_t f0 = std::min<std::size_t>(static_cast<std::size_t>(fPos), frameCount_ - 1u);
    const std::size_t f1 = std::min<std::size_t>(f0 + 1u, frameCount_ - 1u);
    const float fracF = fPos - static_cast<float>(f0);

    const float s00 = data_[f0 * tableSize_ + i0];
    const float s01 = data_[f0 * tableSize_ + i1];
    const float s10 = data_[f1 * tableSize_ + i0];
    const float s11 = data_[f1 * tableSize_ + i1];

    const float v0 = s00 + (s01 - s00) * fracS;
    const float v1 = s10 + (s11 - s10) * fracS;
    return v0 + (v1 - v0) * fracF;
}

std::expected<WavetablePatch, FmWavetableError> WavetablePatch::create(
    const WavetablePatchSpec& spec) {
    if (!std::isfinite(spec.morphPosition) || spec.morphPosition < 0.0f || spec.morphPosition > 1.0f ||
        !std::isfinite(spec.morphEnvDepth) || spec.morphEnvDepth < -1.0f || spec.morphEnvDepth > 1.0f ||
        !validEnv(spec.ampEnv) || !validEnv(spec.morphEnv) ||
        !std::isfinite(spec.pan) || spec.pan < -1.0f || spec.pan > 1.0f ||
        !std::isfinite(spec.masterGain) || spec.masterGain < 0.0f || spec.masterGain > 1.0f) {
        return std::unexpected(FmWavetableError::InvalidParameter);
    }
    return WavetablePatch(spec);
}

WavetableVoiceEngine::WavetableVoiceEngine(
    core::SampleRate sr, WavetableAsset asset, WavetablePatch patch,
    std::size_t maxVoices, core::SampleFrame origin)
    : sampleRate_(sr), asset_(std::move(asset)), patch_(patch),
      cursor_(origin), voices_(maxVoices), backupVoices_(maxVoices) {}

std::expected<WavetableVoiceEngine, EngineError> WavetableVoiceEngine::create(
    core::SampleRate sampleRate, WavetableAsset asset, WavetablePatch patch,
    std::size_t maxVoices, core::SampleFrame origin) {
    if (sampleRate.value() == 0u) return std::unexpected(EngineError::InvalidSampleRate);
    if (maxVoices == 0u) return std::unexpected(EngineError::InvalidCapacity);
    return WavetableVoiceEngine(sampleRate, std::move(asset), patch, maxVoices, origin);
}

void WavetableVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    for (auto& v : voices_) v = VoiceSlot{};
}

std::size_t WavetableVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

std::expected<void, EngineError> WavetableVoiceEngine::applyEvent(const core::SampleEvent& ev) noexcept {
    if (ev.kind == core::EventKind::On) {
        auto slotIdx = selectVoiceSlot(
            std::span<const VoiceSlot>{voices_}, ev.identity, allocPolicy_,
            [](const VoiceSlot& s) noexcept { return s.ampEnv.stage == EnvStage::Release; });
        if (!slotIdx) return std::unexpected(slotIdx.error());
        auto& v = voices_[*slotIdx];
        v = VoiceSlot{};
        v.active = true;
        v.identity = ev.identity;
        v.pitch = ev.pitch;
        v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
        v.ampEnv.stage = EnvStage::Attack;
        v.morphEnv.stage = EnvStage::Attack;
        return {};
    }
    const auto& spec = patch_.spec();
    for (auto& v : voices_) {
        if (v.active && v.identity == ev.identity) {
            if (v.ampEnv.stage == EnvStage::Release) return std::unexpected(EngineError::DuplicateVoiceOff);
            triggerAdsrRelease(v.ampEnv, spec.ampEnv);
            triggerAdsrRelease(v.morphEnv, spec.morphEnv);
            if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
            return {};
        }
    }
    if (allocPolicy_ == VoiceAllocationPolicy::StealOldest) return {};
    return std::unexpected(EngineError::MissingVoiceIdentity);
}

std::expected<RenderBlockResult, EngineError> WavetableVoiceEngine::renderStereoBlock(
    core::SampleFrame begin, core::SampleFrame end,
    std::span<const core::SampleEvent> events, StereoBufferView stereoOut) {
    auto validated = validateStereoRenderWindow(
        begin, end, cursor_, events, stereoOut.left.size(), stereoOut.right.size());
    if (!validated) return std::unexpected(validated.error());
    const std::size_t frameCount = *validated;
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
    };

    const auto& spec = patch_.spec();
    const double sr = static_cast<double>(sampleRate_.value());
    const double invSr = 1.0 / sr;
    const float maxHz = static_cast<float>(sr * 0.45);
    const float gainL = equalPowerPanL(spec.pan);
    const float gainR = equalPowerPanR(spec.pan);
    std::size_t evIdx = 0;

    for (std::size_t s = 0; s < frameCount; ++s) {
        const std::uint64_t curFrame = begin.value() + s;
        while (evIdx < events.size() && events[evIdx].frame.value() == curFrame) {
            if (auto res = applyEvent(events[evIdx++]); !res) {
                restore();
                return std::unexpected(res.error());
            }
        }
        float mix = 0.0f;
        for (auto& v : voices_) {
            if (!v.active) continue;
            const float amp = stepAdsrEnvelope(v.ampEnv, spec.ampEnv);
            const float mEnv = stepAdsrEnvelope(v.morphEnv, spec.morphEnv);
            const float morph = std::clamp(spec.morphPosition + mEnv * spec.morphEnvDepth, 0.0f, 1.0f);
            const double hz = static_cast<double>(midiSemitoneToHz(static_cast<float>(v.pitch.value()), maxHz));
            mix += asset_.sampleBilinear(v.phase, morph) * amp * v.velocityNorm;
            v.phase = wrapPhase01d(v.phase + hz * invSr);
            if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
        }
        const float scaled = mix * spec.masterGain;
        stereoOut.left[s] = std::clamp(scaled * gainL, -1.0f, 1.0f);
        stereoOut.right[s] = std::clamp(scaled * gainR, -1.0f, 1.0f);
    }

    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

} // namespace deluge::audio
