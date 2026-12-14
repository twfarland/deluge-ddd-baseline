// SPDX-License-Identifier: GPL-3.0-or-later
#include "subtractive_engine.hpp"
#include "fast_dsp_math.hpp"
#include "official_param_curves.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kPi = 3.141592653589793238462643383279;

bool isValidWave(Waveform w) noexcept {
    return w == Waveform::Sine || w == Waveform::Saw ||
           w == Waveform::Square || w == Waveform::Triangle;
}

bool isValidFilter(MultiModeFilterKind k) noexcept {
    return k == MultiModeFilterKind::Off || k == MultiModeFilterKind::LowPass ||
           k == MultiModeFilterKind::HighPass || k == MultiModeFilterKind::BandPass ||
           k == MultiModeFilterKind::Ladder24dB || k == MultiModeFilterKind::Ladder12dB;
}

bool isValidEnv(const EnvelopeSpec& e) noexcept {
    return std::isfinite(e.sustainLevel) && e.sustainLevel >= 0.0f && e.sustainLevel <= 1.0f;
}

bool isValidOsc(const OscillatorSpec& o) noexcept {
    return isValidWave(o.waveform) &&
           std::isfinite(o.pulseWidth) && o.pulseWidth >= 0.05f && o.pulseWidth <= 0.95f &&
           o.transposeSemi >= -48 && o.transposeSemi <= 48 &&
           std::isfinite(o.detuneCents) && o.detuneCents >= -50.0f && o.detuneCents <= 50.0f &&
           std::isfinite(o.level) && o.level >= 0.0f && o.level <= 1.0f;
}

bool isValidLfo(const LfoSpec& l) noexcept {
    return isValidWave(l.waveform) &&
           std::isfinite(l.rateHz) && l.rateHz >= 0.01f && l.rateHz <= 50.0f;
}

float nextNoiseFloat(std::uint32_t& state) noexcept {
    if (state == 0u) state = 0x6D2B79F5u;
    std::uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return static_cast<float>(static_cast<std::int32_t>(x)) / 2147483648.0f;
}

} // namespace

std::expected<SubtractivePatch, SubtractivePatchError> SubtractivePatch::create(
    const SubtractivePatchSpec& spec) {
    if (!isValidOsc(spec.osc1) || !isValidOsc(spec.osc2) ||
        !isValidLfo(spec.lfo1) || !isValidLfo(spec.lfo2) ||
        !isValidFilter(spec.filterKind)) {
        return std::unexpected(SubtractivePatchError::UnsupportedEnum);
    }
    if (!isValidEnv(spec.ampEnv) || !isValidEnv(spec.modEnv) ||
        !std::isfinite(spec.noiseLevel) || spec.noiseLevel < 0.0f || spec.noiseLevel > 1.0f ||
        !std::isfinite(spec.cutoffNormalized) || spec.cutoffNormalized < 0.0f || spec.cutoffNormalized > 1.0f ||
        !std::isfinite(spec.resonanceNormalized) || spec.resonanceNormalized < 0.0f || spec.resonanceNormalized > 0.95f ||
        !std::isfinite(spec.pan) || spec.pan < -1.0f || spec.pan > 1.0f ||
        !std::isfinite(spec.masterGain) || spec.masterGain < 0.0f || spec.masterGain > 1.0f ||
        !std::isfinite(spec.ringModMix) || spec.ringModMix < 0.0f || spec.ringModMix > 1.0f ||
        spec.unisonNum < 1u || spec.unisonNum > 8u ||
        !std::isfinite(spec.unisonDetuneCents) || spec.unisonDetuneCents < 0.0f || spec.unisonDetuneCents > 50.0f ||
        !std::isfinite(spec.unisonStereoSpread) || spec.unisonStereoSpread < 0.0f || spec.unisonStereoSpread > 1.0f ||
        !std::isfinite(spec.portamentoSeconds) || spec.portamentoSeconds < 0.0f || spec.portamentoSeconds > 4.0f ||
        !std::isfinite(spec.hpfCutoffNormalized) || spec.hpfCutoffNormalized < 0.0f || spec.hpfCutoffNormalized > 1.0f ||
        !std::isfinite(spec.hpfResonanceNormalized) || spec.hpfResonanceNormalized < 0.0f || spec.hpfResonanceNormalized > 0.92f ||
        !std::isfinite(spec.filterDrive) || spec.filterDrive < 0.0f || spec.filterDrive > 1.0f) {
        return std::unexpected(SubtractivePatchError::InvalidParameter);
    }
    if (spec.modRouteCount > kMaxModRoutes) {
        return std::unexpected(SubtractivePatchError::TooManyModRoutes);
    }
    for (std::size_t i = 0; i < spec.modRouteCount; ++i) {
        const auto& r = spec.modRoutes[i];
        if (!std::isfinite(r.depth) || r.depth < -1.0f || r.depth > 1.0f) {
            return std::unexpected(SubtractivePatchError::InvalidParameter);
        }
        if (static_cast<std::uint8_t>(r.source) > static_cast<std::uint8_t>(ModSource::Env1) ||
            static_cast<std::uint8_t>(r.dest) > static_cast<std::uint8_t>(ModDest::HpfResonance)) {
            return std::unexpected(SubtractivePatchError::UnsupportedEnum);
        }
    }
    return SubtractivePatch(spec);
}

SubtractiveVoiceEngine::SubtractiveVoiceEngine(
    core::SampleRate sr, SubtractivePatch patch, std::size_t maxVoices, core::SampleFrame origin)
    : sampleRate_(sr),
      patch_(patch),
      cursor_(origin),
      rngState_(patch.spec().noiseSeed == 0u ? 0x12345678u : patch.spec().noiseSeed),
      voices_(maxVoices),
      backupVoices_(maxVoices) {}

std::expected<SubtractiveVoiceEngine, EngineError> SubtractiveVoiceEngine::create(
    core::SampleRate sampleRate,
    SubtractivePatch patch,
    std::size_t maxVoices,
    core::SampleFrame origin) {
    if (sampleRate.value() == 0u) return std::unexpected(EngineError::InvalidSampleRate);
    if (maxVoices == 0u) return std::unexpected(EngineError::InvalidCapacity);
    return SubtractiveVoiceEngine(sampleRate, patch, maxVoices, origin);
}

void SubtractiveVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    lfo1Phase_ = 0.0;
    rngState_ = patch_.spec().noiseSeed == 0u ? 0x12345678u : patch_.spec().noiseSeed;
    for (auto& v : voices_) v = VoiceSlot{};
}

std::size_t SubtractiveVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& v : voices_) {
        if (v.active) ++count;
    }
    return count;
}

bool SubtractiveVoiceEngine::setVoiceExpression(
    const core::EventIdentity& id, float aftertouch01, float slide01) noexcept {
    if (!std::isfinite(aftertouch01) || !std::isfinite(slide01)) return false;
    const float at = std::clamp(aftertouch01, 0.0f, 1.0f);
    const float sl = std::clamp(slide01, 0.0f, 1.0f);
    for (auto& v : voices_) {
        if (v.active && v.identity == id) {
            v.aftertouch = at;
            v.slide = sl;
            return true;
        }
    }
    return false;
}

float SubtractiveVoiceEngine::sampleWave(Waveform w, double phase01, float pulseWidth) noexcept {
    switch (w) {
        case Waveform::Sine:
            return fastSin2Pif(static_cast<float>(phase01));
        case Waveform::Saw:
            return static_cast<float>(2.0 * phase01 - 1.0);
        case Waveform::Square:
            return (phase01 < static_cast<double>(pulseWidth)) ? 1.0f : -1.0f;
        case Waveform::Triangle:
            return static_cast<float>((phase01 < 0.5) ? (4.0 * phase01 - 1.0) : (3.0 - 4.0 * phase01));
    }
    return 0.0f;
}

float SubtractiveVoiceEngine::sampleWaveBlep(
    Waveform w, double phase01, double dt, float pulseWidth) noexcept {
    if (w == Waveform::Saw) {
        return static_cast<float>(2.0 * phase01 - 1.0) - polyBlep(phase01, dt);
    }
    if (w == Waveform::Square) {
        const double pw = static_cast<double>(std::clamp(pulseWidth, 0.05f, 0.95f));
        float val = (phase01 < pw) ? 1.0f : -1.0f;
        val += polyBlep(phase01, dt);
        double shifted = phase01 - pw;
        if (shifted < 0.0) shifted += 1.0;
        val -= polyBlep(shifted, dt);
        return val;
    }
    return sampleWave(w, phase01, pulseWidth);
}

SubtractiveVoiceEngine::ModOffsets SubtractiveVoiceEngine::evaluateModMatrix(
    const SubtractivePatchSpec& spec, const VoiceSlot& v,
    float env1, float env2, float lfo1Val, float lfo2Val) noexcept {
    ModOffsets out{};
    for (std::size_t r = 0; r < spec.modRouteCount; ++r) {
        const auto& route = spec.modRoutes[r];
        float src = 0.0f;
        switch (route.source) {
            case ModSource::Env2: src = env2; break;
            case ModSource::Lfo1: src = lfo1Val; break;
            case ModSource::Lfo2: src = lfo2Val; break;
            case ModSource::Velocity: src = v.velocityNorm; break;
            case ModSource::Aftertouch: src = v.aftertouch; break;
            case ModSource::Slide: src = v.slide; break;
            case ModSource::Note: src = static_cast<float>(v.pitch.value() - 60) * (1.0f / 48.0f); break;
            case ModSource::Env1: src = env1; break;
        }
        const float amt = src * route.depth;
        switch (route.dest) {
            case ModDest::PitchSemitones: out.pitch += amt * 12.0f; break;
            case ModDest::Osc2PitchSemitones: out.osc2Pitch += amt * 12.0f; break;
            case ModDest::OscMix: out.oscMix += amt; break;
            case ModDest::Cutoff: out.cutoff += amt; break;
            case ModDest::Resonance: out.resonance += amt; break;
            case ModDest::Volume: out.volume += amt; break;
            case ModDest::Pan: out.pan += amt; break;
            case ModDest::HpfCutoff: out.hpfCutoff += amt; break;
            case ModDest::HpfResonance: out.hpfResonance += amt; break;
        }
    }
    return out;
}

float SubtractiveVoiceEngine::stepFilter(
    const SubtractivePatchSpec& spec, VoiceSlot& v,
    float sig, float modCutoff, float modRes, double sr) noexcept {
    if (spec.filterKind == MultiModeFilterKind::Off) return sig;
    const float driven = (spec.filterDrive > 0.0f)
        ? fastTanhf(sig * (1.0f + spec.filterDrive * 3.0f))
        : sig;
    const float cutNorm = std::clamp(spec.cutoffNormalized + modCutoff, 0.0f, 1.0f);
    const float resNorm = std::clamp(spec.resonanceNormalized + modRes, 0.0f, 0.95f);
    const float srF = static_cast<float>(sr);
    // Official Deluge LPF frequency range (~22Hz..20kHz exponential curve)
    const float cutoffHz = std::clamp(22.0f * fastExp2f(cutNorm * 9.8f), 22.0f, srF * 0.44f);
    const float g = fastTanPosf(static_cast<float>(kPi) * cutoffHz / srF);
    if (spec.filterKind == MultiModeFilterKind::Ladder24dB ||
        spec.filterKind == MultiModeFilterKind::Ladder12dB) {
        // Official Deluge 4-pole / 2-pole zero-delay transistor ladder with soft saturation.
        const float G = g / (1.0f + g);
        const float k = (spec.filterKind == MultiModeFilterKind::Ladder24dB) ? (3.75f * resNorm) : (1.95f * resNorm);
        const float G2 = G * G;
        const float G4 = G2 * G2;
        const float S = (spec.filterKind == MultiModeFilterKind::Ladder24dB)
            ? (G2 * G * v.ladderS[0] + G2 * v.ladderS[1] + G * v.ladderS[2] + v.ladderS[3])
            : (G * v.ladderS[0] + v.ladderS[1]);
        const float u = fastTanhf((driven * (1.0f + 0.35f * resNorm) - k * S) /
                                  (1.0f + k * (spec.filterKind == MultiModeFilterKind::Ladder24dB ? G4 : G2)));
        float x = u;
        const std::size_t poles = (spec.filterKind == MultiModeFilterKind::Ladder24dB) ? 4u : 2u;
        for (std::size_t p = 0; p < poles; ++p) {
            const float lp = (x - v.ladderS[p]) * G + v.ladderS[p];
            v.ladderS[p] = lp + (x - v.ladderS[p]) * G;
            x = lp;
        }
        return x;
    }
    const float k = 2.0f - 1.9f * resNorm;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = driven - v.svfIc2eq;
    const float v1 = a1 * v.svfIc1eq + a2 * v3;
    const float v2 = v.svfIc2eq + a2 * v.svfIc1eq + a3 * v3;
    v.svfIc1eq = 2.0f * v1 - v.svfIc1eq;
    v.svfIc2eq = 2.0f * v2 - v.svfIc2eq;
    if (spec.filterKind == MultiModeFilterKind::LowPass) return v2;
    if (spec.filterKind == MultiModeFilterKind::BandPass) return v1;
    return driven - k * v1 - v2; // HighPass
}

float SubtractiveVoiceEngine::stepHpf(
    const SubtractivePatchSpec& spec, VoiceSlot& v,
    float sig, float modHpfCut, float modHpfRes, double sr) noexcept {
    const float cutNorm = std::clamp(spec.hpfCutoffNormalized + modHpfCut, 0.0f, 1.0f);
    if (cutNorm <= 0.001f) return sig;
    const float resNorm = std::clamp(spec.hpfResonanceNormalized + modHpfRes, 0.0f, 0.92f);
    const float srF = static_cast<float>(sr);
    // 400^cutNorm == 2^(cutNorm * log2(400))
    const float cutoffHz = std::clamp(25.0f * fastExp2f(cutNorm * 8.6438562f), 25.0f, srF * 0.40f);
    const float g = fastTanPosf(static_cast<float>(kPi) * cutoffHz / srF);
    const float k = 2.0f - 1.9f * resNorm;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = sig - v.hpfIc2eq;
    const float v1 = a1 * v.hpfIc1eq + a2 * v3;
    const float v2 = v.hpfIc2eq + a2 * v.hpfIc1eq + a3 * v3;
    v.hpfIc1eq = 2.0f * v1 - v.hpfIc1eq;
    v.hpfIc2eq = 2.0f * v2 - v.hpfIc2eq;
    return sig - k * v1 - v2;
}

std::expected<void, EngineError> SubtractiveVoiceEngine::applyEvent(const core::SampleEvent& ev) noexcept {
    if (ev.kind == core::EventKind::On) {
        if (patch_.spec().legatoMode) {
            for (auto& v : voices_) {
                if (v.active && v.identity != ev.identity) {
                    v.identity = ev.identity;
                    v.pitch = ev.pitch;
                    v.velocity = ev.velocity;
                    v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
                    lastTriggeredSemi_ = static_cast<double>(ev.pitch.value());
                    hasLastTriggeredSemi_ = true;
                    if (v.ampEnv.stage == EnvStage::Release || v.ampEnv.stage == EnvStage::Idle) {
                        v.ampEnv.stage = EnvStage::Attack;
                    }
                    return {};
                }
            }
        }
        auto slotIdx = selectVoiceSlot(
            std::span<const VoiceSlot>{voices_}, ev.identity, allocPolicy_,
            [](const VoiceSlot& s) noexcept { return s.ampEnv.stage == EnvStage::Release; });
        if (!slotIdx) return std::unexpected(slotIdx.error());
        auto& v = voices_[*slotIdx];
        v = VoiceSlot{};
        v.active = true;
        v.identity = ev.identity;
        v.pitch = ev.pitch;
        v.velocity = ev.velocity;
        v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
        const double targetSemi = static_cast<double>(ev.pitch.value());
        v.glideSemi = (patch_.spec().portamentoSeconds > 0.0005f && hasLastTriggeredSemi_)
            ? lastTriggeredSemi_ : targetSemi;
        lastTriggeredSemi_ = targetSemi;
        hasLastTriggeredSemi_ = true;
        for (std::size_t u = 0; u < v.unisonPhases.size(); ++u) {
            v.unisonPhases[u] = static_cast<double>(u) / 8.0;
        }
        v.ampEnv.stage = EnvStage::Attack;
        v.modEnv.stage = EnvStage::Attack;
        return {};
    }

    for (auto& v : voices_) {
        if (v.active && v.identity == ev.identity) {
            if (v.ampEnv.stage == EnvStage::Release) return std::unexpected(EngineError::DuplicateVoiceOff);
            triggerAdsrRelease(v.ampEnv, patch_.spec().ampEnv);
            triggerAdsrRelease(v.modEnv, patch_.spec().modEnv);
            if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
            return {};
        }
    }
    if (allocPolicy_ == VoiceAllocationPolicy::StealOldest) return {};
    return std::unexpected(EngineError::MissingVoiceIdentity);
}

float SubtractiveVoiceEngine::renderOsc1Unison(
    VoiceSlot& v, const SubtractivePatchSpec& spec, double semi1, double sr, float& outPanBias) noexcept {
    const float maxHz = static_cast<float>(sr * 0.45);
    const float baseHz = midiSemitoneToHz(static_cast<float>(semi1), maxHz);
    const float invSr = 1.0f / static_cast<float>(sr);
    if (spec.unisonNum <= 1u) {
        return sampleWaveBlep(spec.osc1.waveform, v.osc1Phase, static_cast<double>(baseHz * invSr), spec.osc1.pulseWidth);
    }
    const float invCount = 1.0f / static_cast<float>(spec.unisonNum);
    const float denom = static_cast<float>(spec.unisonNum - 1u);
    float acc = 0.0f;
    for (std::uint8_t u = 0; u < spec.unisonNum; ++u) {
        const float norm = (static_cast<float>(u) / denom) * 2.0f - 1.0f;
        const float uHz = std::clamp(baseHz * fastExp2f(norm * (spec.unisonDetuneCents / 1200.0f)), 1.0f, maxHz);
        const double dt = static_cast<double>(uHz * invSr);
        const float w = sampleWaveBlep(spec.osc1.waveform, v.unisonPhases[u], dt, spec.osc1.pulseWidth);
        acc += w * invCount;
        outPanBias += w * (norm * invCount) * spec.unisonStereoSpread;
        v.unisonPhases[u] = wrapPhase01d(v.unisonPhases[u] + dt);
    }
    return acc;
}

void SubtractiveVoiceEngine::renderVoiceSample(
    VoiceSlot& v, const SubtractivePatchSpec& spec,
    float lfo1Val, double lfo2Inc, double sr, float& mixL, float& mixR) noexcept {
    const bool ampInAttack = (v.ampEnv.stage == EnvStage::Attack);
    const float env1Raw = stepAdsrEnvelope(v.ampEnv, spec.ampEnv);
    const float env1 = (spec.curvedAttack && ampInAttack) ? officialCurvedAttack(env1Raw) : env1Raw;
    const float env2 = stepAdsrEnvelope(v.modEnv, spec.modEnv);
    const float lfo2Val = sampleWave(spec.lfo2.waveform, v.lfo2Phase, 0.5f);
    v.lfo2Phase = wrapPhase01d(v.lfo2Phase + lfo2Inc);

    const ModOffsets mod = evaluateModMatrix(spec, v, env1, env2, lfo1Val, lfo2Val);

    const double targetSemi = static_cast<double>(v.pitch.value());
    if (spec.portamentoSeconds > 0.0005f) {
        // exp(-4 / (t * sr)) == 2^(-5.7707802 / (t * sr))
        const float alpha = 1.0f - fastExp2f(-5.7707802f / (spec.portamentoSeconds * static_cast<float>(sr)));
        v.glideSemi += (targetSemi - v.glideSemi) * static_cast<double>(alpha);
    } else {
        v.glideSemi = targetSemi;
    }
    const double baseSemi = v.glideSemi + static_cast<double>(mod.pitch);
    const double semi1 = baseSemi + static_cast<double>(spec.osc1.transposeSemi) +
                         static_cast<double>(spec.osc1.detuneCents) / 100.0;
    const double semi2 = baseSemi + static_cast<double>(spec.osc2.transposeSemi) +
                         static_cast<double>(spec.osc2.detuneCents) / 100.0 +
                         static_cast<double>(mod.osc2Pitch);
    const float srF = static_cast<float>(sr);
    const float invSrF = 1.0f / srF;
    const float maxHz = srF * 0.45f;
    const double invSr = static_cast<double>(invSrF);
    const double hz1 = static_cast<double>(midiSemitoneToHz(static_cast<float>(semi1), maxHz));
    const double hz2 = static_cast<double>(midiSemitoneToHz(static_cast<float>(semi2), maxHz));

    float unisonPanBias = 0.0f;
    const float o1 = renderOsc1Unison(v, spec, semi1, sr, unisonPanBias);
    const float o2 = sampleWaveBlep(spec.osc2.waveform, v.osc2Phase, hz2 * invSr, spec.osc2.pulseWidth);
    const float noise = (spec.noiseLevel > 0.0f) ? (nextNoiseFloat(rngState_) * spec.noiseLevel) : 0.0f;

    v.osc1Phase += hz1 * invSr;
    const bool osc1Wrapped = (v.osc1Phase >= 1.0);
    v.osc1Phase = wrapPhase01d(v.osc1Phase);
    if (spec.osc2Sync && osc1Wrapped) {
        v.osc2Phase = 0.0;
    } else {
        v.osc2Phase = wrapPhase01d(v.osc2Phase + hz2 * invSr);
    }

    const float lvl1 = std::clamp(spec.osc1.level - mod.oscMix * 0.5f, 0.0f, 1.0f);
    const float lvl2 = std::clamp(spec.osc2.level + mod.oscMix * 0.5f, 0.0f, 1.0f);
    const float oscSum = o1 * lvl1 + o2 * lvl2;
    const float ring = o1 * o2;
    const float preFilter = oscSum * (1.0f - spec.ringModMix) + ring * spec.ringModMix + noise;
    const float lpfOut = stepFilter(spec, v, preFilter, mod.cutoff, mod.resonance, sr);
    const float filtered = stepHpf(spec, v, lpfOut, mod.hpfCutoff, mod.hpfResonance, sr);

    const float velScale = spec.curvedAttack ? (0.40f + 0.85f * v.velocityNorm) : v.velocityNorm;
    const float outSample = filtered * std::clamp(env1 * velScale * (1.0f + mod.volume), 0.0f, 2.0f);
    const float pan = std::clamp(spec.pan + mod.pan, -1.0f, 1.0f);
    mixL += (outSample - unisonPanBias * 0.15f * env1) * equalPowerPanL(pan);
    mixR += (outSample + unisonPanBias * 0.15f * env1) * equalPowerPanR(pan);

    if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
}

std::expected<RenderBlockResult, EngineError> SubtractiveVoiceEngine::renderStereoBlock(
    core::SampleFrame begin,
    core::SampleFrame end,
    std::span<const core::SampleEvent> events,
    StereoBufferView stereoOut) {
    auto validated = validateStereoRenderWindow(
        begin, end, cursor_, events, stereoOut.left.size(), stereoOut.right.size());
    if (!validated) return std::unexpected(validated.error());
    const std::size_t frameCount = *validated;
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const double savedLfo1 = lfo1Phase_;
    const std::uint32_t savedRng = rngState_;
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
        lfo1Phase_ = savedLfo1;
        rngState_ = savedRng;
    };

    const auto& spec = patch_.spec();
    const double sr = static_cast<double>(sampleRate_.value());
    const double lfo1Inc = static_cast<double>(spec.lfo1.rateHz) / sr;
    const double lfo2Inc = static_cast<double>(spec.lfo2.rateHz) / sr;
    std::size_t evIdx = 0;

    for (std::size_t s = 0; s < frameCount; ++s) {
        const std::uint64_t curFrame = begin.value() + s;
        while (evIdx < events.size() && events[evIdx].frame.value() == curFrame) {
            if (auto res = applyEvent(events[evIdx++]); !res) {
                restore();
                return std::unexpected(res.error());
            }
        }

        const float lfo1Val = sampleWave(spec.lfo1.waveform, lfo1Phase_, 0.5f);
        lfo1Phase_ = wrapPhase01d(lfo1Phase_ + lfo1Inc);

        float mixL = 0.0f;
        float mixR = 0.0f;
        for (auto& v : voices_) {
            if (v.active) renderVoiceSample(v, spec, lfo1Val, lfo2Inc, sr, mixL, mixR);
        }
        stereoOut.left[s] = std::clamp(mixL * spec.masterGain, -1.0f, 1.0f);
        stereoOut.right[s] = std::clamp(mixR * spec.masterGain, -1.0f, 1.0f);
    }

    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

void SubtractiveVoiceEngine::setLiveFilter(
    float cutoffNormalized,
    float resonanceNormalized) noexcept {
    if (!std::isfinite(cutoffNormalized) || !std::isfinite(resonanceNormalized)) return;
    SubtractivePatchSpec updated = patch_.spec();
    updated.cutoffNormalized = std::clamp(cutoffNormalized, 0.02f, 0.99f);
    updated.resonanceNormalized = std::clamp(resonanceNormalized, 0.0f, 0.92f);
    if (auto p = SubtractivePatch::create(updated)) patch_ = *p;
}

void SubtractiveVoiceEngine::setLiveDualFilter(
    float lpfCutoff, float lpfResonance, float hpfCutoff, float hpfResonance) noexcept {
    if (!std::isfinite(lpfCutoff) || !std::isfinite(lpfResonance) ||
        !std::isfinite(hpfCutoff) || !std::isfinite(hpfResonance)) return;
    SubtractivePatchSpec updated = patch_.spec();
    updated.cutoffNormalized = std::clamp(lpfCutoff, 0.02f, 0.99f);
    updated.resonanceNormalized = std::clamp(lpfResonance, 0.0f, 0.92f);
    updated.hpfCutoffNormalized = std::clamp(hpfCutoff, 0.0f, 0.98f);
    updated.hpfResonanceNormalized = std::clamp(hpfResonance, 0.0f, 0.90f);
    if (auto p = SubtractivePatch::create(updated)) patch_ = *p;
}

void SubtractiveVoiceEngine::setLivePatchSpec(const SubtractivePatchSpec& spec) noexcept {
    if (auto p = SubtractivePatch::create(spec)) patch_ = *p;
}

} // namespace deluge::audio
