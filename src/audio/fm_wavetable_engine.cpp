// SPDX-License-Identifier: GPL-3.0-or-later
#include "fm_wavetable_engine.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

bool validEnv(const EnvelopeSpec& e) noexcept {
    return std::isfinite(e.sustainLevel) && e.sustainLevel >= 0.0f && e.sustainLevel <= 1.0f;
}

bool validMod(const FmModulatorSpec& m) noexcept {
    return std::isfinite(m.ratio) && m.ratio >= 0.125f && m.ratio <= 16.0f &&
           std::isfinite(m.index) && m.index >= 0.0f && m.index <= 8.0f &&
           std::isfinite(m.feedback) && m.feedback >= 0.0f && m.feedback <= 1.0f &&
           validEnv(m.env);
}

} // namespace

std::expected<OriginalFmPatch, FmWavetableError> OriginalFmPatch::create(
    const OriginalFmPatchSpec& spec) {
    if (!std::isfinite(spec.carrierFeedback) || spec.carrierFeedback < 0.0f || spec.carrierFeedback > 1.0f ||
        !validEnv(spec.ampEnv) || !validMod(spec.mod1) || !validMod(spec.mod2) ||
        !std::isfinite(spec.pan) || spec.pan < -1.0f || spec.pan > 1.0f ||
        !std::isfinite(spec.masterGain) || spec.masterGain < 0.0f || spec.masterGain > 1.0f) {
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
    for (auto& v : voices_) v = VoiceSlot{};
}

std::size_t OriginalFmVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

float OriginalFmVoiceEngine::stepEnv(EnvState& st, const EnvelopeSpec& spec) noexcept {
    if (st.stage == EnvStage::Idle) return 0.0f;
    if (st.stage == EnvStage::Attack) {
        if (spec.attackFrames == 0u) {
            st.level = 1.0f;
            st.stage = (spec.decayFrames > 0u) ? EnvStage::Decay : EnvStage::Sustain;
            st.stageFrame = 0;
        } else {
            st.level = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.attackFrames), 0.0f, 1.0f);
            if (++st.stageFrame >= spec.attackFrames) {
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
            const float frac = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.decayFrames), 0.0f, 1.0f);
            st.level = 1.0f - (1.0f - spec.sustainLevel) * frac;
            if (++st.stageFrame >= spec.decayFrames) {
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
    if (spec.releaseFrames == 0u) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
        return 0.0f;
    }
    const float frac = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.releaseFrames), 0.0f, 1.0f);
    st.level = st.releaseStart * (1.0f - frac);
    if (++st.stageFrame >= spec.releaseFrames) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
    }
    return st.level;
}

void OriginalFmVoiceEngine::triggerRelease(EnvState& st, const EnvelopeSpec& spec) noexcept {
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

std::expected<RenderBlockResult, EngineError> OriginalFmVoiceEngine::renderStereoBlock(
    core::SampleFrame begin, core::SampleFrame end,
    std::span<const core::SampleEvent> events, StereoBufferView stereoOut) {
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
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
    };

    const auto& spec = patch_.spec();
    const double sr = static_cast<double>(sampleRate_.value());
    const float gainL = std::sqrt(0.5f * (1.0f - spec.pan));
    const float gainR = std::sqrt(0.5f * (1.0f + spec.pan));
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
                    if (!voices_[i].active && freeIdx == voices_.size()) freeIdx = i;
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
                v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
                v.ampEnv.stage = EnvStage::Attack;
                v.mod1Env.stage = EnvStage::Attack;
                v.mod2Env.stage = EnvStage::Attack;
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
                triggerRelease(v.mod1Env, spec.mod1.env);
                triggerRelease(v.mod2Env, spec.mod2.env);
                if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
            }
        }

        float mix = 0.0f;
        for (auto& v : voices_) {
            if (!v.active) continue;
            const float amp = stepEnv(v.ampEnv, spec.ampEnv);
            const float m1Env = stepEnv(v.mod1Env, spec.mod1.env);
            const float m2Env = stepEnv(v.mod2Env, spec.mod2.env);

            const double baseHz = std::clamp(
                440.0 * std::exp2((static_cast<double>(v.pitch.value()) - 69.0) / 12.0), 1.0, sr * 0.45);
            const double m2Phase = kTwoPi * v.mod2Phase + static_cast<double>(spec.mod2.feedback * v.mod2Prev);
            const float m2Out = static_cast<float>(std::sin(m2Phase)) * spec.mod2.index * m2Env;
            v.mod2Prev = m2Out;

            double m1Phase = kTwoPi * v.mod1Phase + static_cast<double>(spec.mod1.feedback * v.mod1Prev);
            if (spec.mod2ToMod1) m1Phase += static_cast<double>(m2Out);
            const float m1Out = static_cast<float>(std::sin(m1Phase)) * spec.mod1.index * m1Env;
            v.mod1Prev = m1Out;

            double cPhase = kTwoPi * v.carrierPhase + static_cast<double>(spec.carrierFeedback * v.carrierPrev) +
                            static_cast<double>(m1Out);
            if (!spec.mod2ToMod1) cPhase += static_cast<double>(m2Out);
            const float cOut = static_cast<float>(std::sin(cPhase));
            v.carrierPrev = cOut;

            v.carrierPhase += baseHz / sr;
            v.carrierPhase -= std::floor(v.carrierPhase);
            v.mod1Phase += (baseHz * static_cast<double>(spec.mod1.ratio)) / sr;
            v.mod1Phase -= std::floor(v.mod1Phase);
            v.mod2Phase += (baseHz * static_cast<double>(spec.mod2.ratio)) / sr;
            v.mod2Phase -= std::floor(v.mod2Phase);

            mix += cOut * amp * v.velocityNorm;
            if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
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
    const double wrapped = phase01 - std::floor(phase01);
    const double pos = wrapped * static_cast<double>(tableSize_);
    const std::size_t i0 = static_cast<std::size_t>(pos) % tableSize_;
    const std::size_t i1 = (i0 + 1u) % tableSize_;
    const float fracS = static_cast<float>(pos - std::floor(pos));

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

float WavetableVoiceEngine::stepEnv(EnvState& st, const EnvelopeSpec& spec) noexcept {
    if (st.stage == EnvStage::Idle) return 0.0f;
    if (st.stage == EnvStage::Attack) {
        if (spec.attackFrames == 0u) {
            st.level = 1.0f;
            st.stage = (spec.decayFrames > 0u) ? EnvStage::Decay : EnvStage::Sustain;
            st.stageFrame = 0;
        } else {
            st.level = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.attackFrames), 0.0f, 1.0f);
            if (++st.stageFrame >= spec.attackFrames) {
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
            const float frac = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.decayFrames), 0.0f, 1.0f);
            st.level = 1.0f - (1.0f - spec.sustainLevel) * frac;
            if (++st.stageFrame >= spec.decayFrames) {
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
    if (spec.releaseFrames == 0u) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
        return 0.0f;
    }
    const float frac = std::clamp(static_cast<float>(st.stageFrame + 1u) / static_cast<float>(spec.releaseFrames), 0.0f, 1.0f);
    st.level = st.releaseStart * (1.0f - frac);
    if (++st.stageFrame >= spec.releaseFrames) {
        st.level = 0.0f;
        st.stage = EnvStage::Idle;
    }
    return st.level;
}

void WavetableVoiceEngine::triggerRelease(EnvState& st, const EnvelopeSpec& spec) noexcept {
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

std::expected<RenderBlockResult, EngineError> WavetableVoiceEngine::renderStereoBlock(
    core::SampleFrame begin, core::SampleFrame end,
    std::span<const core::SampleEvent> events, StereoBufferView stereoOut) {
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
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
    };

    const auto& spec = patch_.spec();
    const double sr = static_cast<double>(sampleRate_.value());
    const float gainL = std::sqrt(0.5f * (1.0f - spec.pan));
    const float gainR = std::sqrt(0.5f * (1.0f + spec.pan));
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
                    if (!voices_[i].active && freeIdx == voices_.size()) freeIdx = i;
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
                v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
                v.ampEnv.stage = EnvStage::Attack;
                v.morphEnv.stage = EnvStage::Attack;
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
                triggerRelease(v.morphEnv, spec.morphEnv);
                if (v.ampEnv.stage == EnvStage::Idle) v.active = false;
            }
        }

        float mix = 0.0f;
        for (auto& v : voices_) {
            if (!v.active) continue;
            const float amp = stepEnv(v.ampEnv, spec.ampEnv);
            const float mEnv = stepEnv(v.morphEnv, spec.morphEnv);
            const float morph = std::clamp(spec.morphPosition + mEnv * spec.morphEnvDepth, 0.0f, 1.0f);
            const double hz = std::clamp(
                440.0 * std::exp2((static_cast<double>(v.pitch.value()) - 69.0) / 12.0), 1.0, sr * 0.45);
            const float sample = asset_.sampleBilinear(v.phase, morph);
            v.phase += hz / sr;
            v.phase -= std::floor(v.phase);
            mix += sample * amp * v.velocityNorm;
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
