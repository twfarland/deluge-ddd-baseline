// SPDX-License-Identifier: GPL-3.0-or-later
#include "subtractive_engine.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kPi = 3.141592653589793238462643383279;

bool isValidWave(Waveform w) noexcept {
    return w == Waveform::Sine || w == Waveform::Saw ||
           w == Waveform::Square || w == Waveform::Triangle;
}

bool isValidFilter(MultiModeFilterKind k) noexcept {
    return k == MultiModeFilterKind::Off || k == MultiModeFilterKind::LowPass ||
           k == MultiModeFilterKind::HighPass || k == MultiModeFilterKind::BandPass;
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
        !std::isfinite(spec.masterGain) || spec.masterGain < 0.0f || spec.masterGain > 1.0f) {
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
        if (static_cast<std::uint8_t>(r.source) > static_cast<std::uint8_t>(ModSource::Slide) ||
            static_cast<std::uint8_t>(r.dest) > static_cast<std::uint8_t>(ModDest::Pan)) {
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
            return static_cast<float>(std::sin(kTwoPi * phase01));
        case Waveform::Saw:
            return static_cast<float>(2.0 * phase01 - 1.0);
        case Waveform::Square:
            return (phase01 < static_cast<double>(pulseWidth)) ? 1.0f : -1.0f;
        case Waveform::Triangle:
            return static_cast<float>((phase01 < 0.5) ? (4.0 * phase01 - 1.0) : (3.0 - 4.0 * phase01));
    }
    return 0.0f;
}

float SubtractiveVoiceEngine::stepEnv(EnvState& st, const EnvelopeSpec& spec) noexcept {
    if (st.stage == EnvStage::Idle) return 0.0f;
    if (st.stage == EnvStage::Attack) {
        if (spec.attackFrames == 0u) {
            st.level = 1.0f;
            st.stage = (spec.decayFrames > 0u) ? EnvStage::Decay : EnvStage::Sustain;
            st.stageFrame = 0;
        } else {
            const float next = static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.attackFrames);
            st.level = std::clamp(next, 0.0f, 1.0f);
            ++st.stageFrame;
            if (st.stageFrame >= spec.attackFrames) {
                st.stage = (spec.decayFrames > 0u) ? EnvStage::Decay : EnvStage::Sustain;
                st.stageFrame = 0;
            }
            return st.level;
        }
    }
    if (st.stage == EnvStage::Decay) {
        if (spec.decayFrames == 0u) {
            st.level = spec.sustainLevel;
            st.stage = EnvStage::Sustain;
            st.stageFrame = 0;
        } else {
            const float frac = static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.decayFrames);
            st.level = 1.0f - (1.0f - spec.sustainLevel) * std::clamp(frac, 0.0f, 1.0f);
            ++st.stageFrame;
            if (st.stageFrame >= spec.decayFrames) {
                st.stage = EnvStage::Sustain;
                st.stageFrame = 0;
            }
            return st.level;
        }
    }
    if (st.stage == EnvStage::Sustain) {
        st.level = spec.sustainLevel;
        return st.level;
    }
    // Release
    if (spec.releaseFrames == 0u) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
        return 0.0f;
    }
    const float frac = static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.releaseFrames);
    st.level = st.releaseStart * (1.0f - std::clamp(frac, 0.0f, 1.0f));
    ++st.stageFrame;
    if (st.stageFrame >= spec.releaseFrames) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
    }
    return st.level;
}

void SubtractiveVoiceEngine::triggerRelease(EnvState& st, const EnvelopeSpec& spec) noexcept {
    if (spec.releaseFrames == 0u || st.level <= 0.0f) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
        st.stageFrame = 0;
    } else {
        st.releaseStart = st.level;
        st.stage = EnvStage::Release;
        st.stageFrame = 0;
    }
}

std::expected<RenderBlockResult, EngineError> SubtractiveVoiceEngine::renderStereoBlock(
    core::SampleFrame begin,
    core::SampleFrame end,
    std::span<const core::SampleEvent> events,
    StereoBufferView stereoOut) {
    if (end.value() < begin.value()) return std::unexpected(EngineError::InvalidRange);
    if (begin != cursor_) return std::unexpected(EngineError::NonContiguousBegin);
    const std::uint64_t frameCount64 = end.value() - begin.value();
    if (!std::in_range<std::size_t>(frameCount64)) return std::unexpected(EngineError::BufferTooSmall);
    const std::size_t frameCount = static_cast<std::size_t>(frameCount64);
    if (stereoOut.left.size() < frameCount || stereoOut.right.size() < frameCount) {
        return std::unexpected(EngineError::BufferTooSmall);
    }

    std::uint64_t prevFrame = begin.value();
    for (const auto& ev : events) {
        const auto f = ev.frame.value();
        if (f < begin.value() || f >= end.value()) return std::unexpected(EngineError::EventOutOfRange);
        if (f < prevFrame) return std::unexpected(EngineError::UnorderedEvents);
        prevFrame = f;
    }
    if (frameCount == 0u) {
        return RenderBlockResult{0u, activeVoiceCount()};
    }

    // Zero-allocation rollback snapshot using pre-allocated backupVoices_.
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
            const auto& ev = events[evIdx++];
            if (ev.kind == core::EventKind::On) {
                std::size_t freeIdx = voices_.size();
                for (std::size_t i = 0; i < voices_.size(); ++i) {
                    if (voices_[i].active && voices_[i].identity == ev.identity) {
                        restore();
                        return std::unexpected(EngineError::DuplicateVoiceIdentity);
                    }
                    if (!voices_[i].active && freeIdx == voices_.size()) {
                        freeIdx = i;
                    }
                }
                if (freeIdx == voices_.size()) {
                    restore();
                    return std::unexpected(EngineError::VoiceCapacityExceeded);
                }
                auto& v = voices_[freeIdx];
                v = VoiceSlot{};
                v.active = true;
                v.identity = ev.identity;
                v.pitch = ev.pitch;
                v.velocity = ev.velocity;
                v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
                v.ampEnv.stage = EnvStage::Attack;
                v.modEnv.stage = EnvStage::Attack;
            } else {
                std::size_t matchIdx = voices_.size();
                for (std::size_t i = 0; i < voices_.size(); ++i) {
                    if (voices_[i].active && voices_[i].identity == ev.identity) {
                        matchIdx = i;
                        break;
                    }
                }
                if (matchIdx == voices_.size()) {
                    restore();
                    return std::unexpected(EngineError::MissingVoiceIdentity);
                }
                auto& v = voices_[matchIdx];
                if (v.ampEnv.stage == EnvStage::Release) {
                    restore();
                    return std::unexpected(EngineError::DuplicateVoiceOff);
                }
                triggerRelease(v.ampEnv, spec.ampEnv);
                triggerRelease(v.modEnv, spec.modEnv);
                if (v.ampEnv.stage == EnvStage::Idle) {
                    v.active = false;
                }
            }
        }

        const float lfo1Val = sampleWave(spec.lfo1.waveform, lfo1Phase_, 0.5f);
        lfo1Phase_ += lfo1Inc;
        lfo1Phase_ -= std::floor(lfo1Phase_);

        float mixL = 0.0f;
        float mixR = 0.0f;

        for (auto& v : voices_) {
            if (!v.active) continue;
            const float env1 = stepEnv(v.ampEnv, spec.ampEnv);
            const float env2 = stepEnv(v.modEnv, spec.modEnv);
            const float lfo2Val = sampleWave(spec.lfo2.waveform, v.lfo2Phase, 0.5f);
            v.lfo2Phase += lfo2Inc;
            v.lfo2Phase -= std::floor(v.lfo2Phase);

            // Evaluate modulation matrix.
            float modPitch = 0.0f;
            float modOsc2Pitch = 0.0f;
            float modOscMix = 0.0f;
            float modCutoff = 0.0f;
            float modRes = 0.0f;
            float modVol = 0.0f;
            float modPan = 0.0f;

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
                }
                const float amt = src * route.depth;
                switch (route.dest) {
                    case ModDest::PitchSemitones: modPitch += amt * 12.0f; break;
                    case ModDest::Osc2PitchSemitones: modOsc2Pitch += amt * 12.0f; break;
                    case ModDest::OscMix: modOscMix += amt; break;
                    case ModDest::Cutoff: modCutoff += amt; break;
                    case ModDest::Resonance: modRes += amt; break;
                    case ModDest::Volume: modVol += amt; break;
                    case ModDest::Pan: modPan += amt; break;
                }
            }

            const double baseSemi = static_cast<double>(v.pitch.value()) + static_cast<double>(modPitch);
            const double semi1 = baseSemi + static_cast<double>(spec.osc1.transposeSemi) +
                                 static_cast<double>(spec.osc1.detuneCents) / 100.0;
            const double semi2 = baseSemi + static_cast<double>(spec.osc2.transposeSemi) +
                                 static_cast<double>(spec.osc2.detuneCents) / 100.0 +
                                 static_cast<double>(modOsc2Pitch);

            const double hz1 = std::clamp(440.0 * std::exp2((semi1 - 69.0) / 12.0), 1.0, sr * 0.45);
            const double hz2 = std::clamp(440.0 * std::exp2((semi2 - 69.0) / 12.0), 1.0, sr * 0.45);

            const float o1 = sampleWave(spec.osc1.waveform, v.osc1Phase, spec.osc1.pulseWidth);
            const float o2 = sampleWave(spec.osc2.waveform, v.osc2Phase, spec.osc2.pulseWidth);
            const float noise = (spec.noiseLevel > 0.0f) ? (nextNoiseFloat(rngState_) * spec.noiseLevel) : 0.0f;

            v.osc1Phase += hz1 / sr;
            const bool osc1Wrapped = (v.osc1Phase >= 1.0);
            v.osc1Phase -= std::floor(v.osc1Phase);
            if (spec.osc2Sync && osc1Wrapped) {
                v.osc2Phase = 0.0;
            } else {
                v.osc2Phase += hz2 / sr;
                v.osc2Phase -= std::floor(v.osc2Phase);
            }

            const float lvl1 = std::clamp(spec.osc1.level - modOscMix * 0.5f, 0.0f, 1.0f);
            const float lvl2 = std::clamp(spec.osc2.level + modOscMix * 0.5f, 0.0f, 1.0f);
            float sig = o1 * lvl1 + o2 * lvl2 + noise;

            // TPT SVF (unconditionally stable across pitches 0..127 and extreme modulation).
            if (spec.filterKind != MultiModeFilterKind::Off) {
                const float cutNorm = std::clamp(spec.cutoffNormalized + modCutoff, 0.0f, 1.0f);
                const float resNorm = std::clamp(spec.resonanceNormalized + modRes, 0.0f, 0.95f);
                const double cutoffHz = std::clamp(
                    30.0 * std::pow(600.0, static_cast<double>(cutNorm)), 30.0, sr * 0.42);
                const float g = static_cast<float>(std::tan(kPi * cutoffHz / sr));
                const float k = 2.0f - 1.9f * resNorm;
                const float a1 = 1.0f / (1.0f + g * (g + k));
                const float a2 = g * a1;
                const float a3 = g * a2;
                const float v3 = sig - v.svfIc2eq;
                const float v1 = a1 * v.svfIc1eq + a2 * v3;
                const float v2 = v.svfIc2eq + a2 * v.svfIc1eq + a3 * v3;
                v.svfIc1eq = 2.0f * v1 - v.svfIc1eq;
                v.svfIc2eq = 2.0f * v2 - v.svfIc2eq;
                if (spec.filterKind == MultiModeFilterKind::LowPass) sig = v2;
                else if (spec.filterKind == MultiModeFilterKind::BandPass) sig = v1;
                else sig = sig - k * v1 - v2; // HighPass
            }

            const float amp = std::clamp(env1 * v.velocityNorm * (1.0f + modVol), 0.0f, 2.0f);
            const float outSample = sig * amp;
            const float pan = std::clamp(spec.pan + modPan, -1.0f, 1.0f);
            const float gainL = std::sqrt(0.5f * (1.0f - pan));
            const float gainR = std::sqrt(0.5f * (1.0f + pan));
            mixL += outSample * gainL;
            mixR += outSample * gainR;

            if (v.ampEnv.stage == EnvStage::Idle) {
                v.active = false;
            }
        }

        stereoOut.left[s] = std::clamp(mixL * spec.masterGain, -1.0f, 1.0f);
        stereoOut.right[s] = std::clamp(mixR * spec.masterGain, -1.0f, 1.0f);
    }

    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

} // namespace deluge::audio
