// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx_mixer.hpp"
#include "fast_dsp_math.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

bool validBusInputs(std::span<const StereoBusInput> buses, std::size_t n) noexcept {
    for (const auto& b : buses) {
        if (b.left.size() < n || b.right.size() < n) return false;
        if (!std::isfinite(b.gain) || b.gain < 0.0f || b.gain > 2.0f ||
            !std::isfinite(b.pan) || b.pan < -1.0f || b.pan > 1.0f ||
            !std::isfinite(b.delaySend) || b.delaySend < 0.0f || b.delaySend > 1.0f ||
            !std::isfinite(b.reverbSend) || b.reverbSend < 0.0f || b.reverbSend > 1.0f ||
            !std::isfinite(b.sidechainSend) || b.sidechainSend < 0.0f || b.sidechainSend > 1.0f) {
            return false;
        }
    }
    return true;
}

void accumulateBus(
    const StereoBusInput& b,
    const float* scCurve,
    StereoBufferView masterOut,
    float* delayL, float* delayR,
    float* reverbL, float* reverbR) noexcept {
    const std::size_t n = masterOut.left.size();
    const float gainL = equalPowerPanL(b.pan) * b.gain;
    const float gainR = equalPowerPanR(b.pan) * b.gain;
    const float dGainL = gainL * b.delaySend;
    const float dGainR = gainR * b.delaySend;
    const float rGainL = gainL * b.reverbSend;
    const float rGainR = gainR * b.reverbSend;

    if (b.sidechainSend <= 0.0f) {
        simdAccumulateScaled(masterOut.left.data(), b.left.data(), gainL, n);
        simdAccumulateScaled(masterOut.right.data(), b.right.data(), gainR, n);
        simdAccumulateScaled(delayL, b.left.data(), dGainL, n);
        simdAccumulateScaled(delayR, b.right.data(), dGainR, n);
        simdAccumulateScaled(reverbL, b.left.data(), rGainL, n);
        simdAccumulateScaled(reverbR, b.right.data(), rGainR, n);
        return;
    }

    const float s = std::clamp(b.sidechainSend, 0.0f, 1.0f);
    // Official Deluge volumePostReverbSend: dry & delay duck with sidechain; reverb send is pre-sidechain!
    simdAccumulateDuckScaled(masterOut.left.data(), b.left.data(), scCurve, gainL, s, n);
    simdAccumulateDuckScaled(masterOut.right.data(), b.right.data(), scCurve, gainR, s, n);
    simdAccumulateDuckScaled(delayL, b.left.data(), scCurve, dGainL, s, n);
    simdAccumulateDuckScaled(delayR, b.right.data(), scCurve, dGainR, s, n);
    simdAccumulateScaled(reverbL, b.left.data(), rGainL, n);
    simdAccumulateScaled(reverbR, b.right.data(), rGainR, n);
}

} // namespace

StereoMasterMixer::StereoMasterMixer(
    core::SampleRate sampleRate,
    std::size_t maxBlockFrames,
    StereoDelayFx delay,
    StereoReverbFx reverb,
    StereoModFx mod,
    ToneAndGritFx tone,
    LiveStutterFx stutter)
    : sampleRate_(sampleRate),
      maxBlockFrames_(maxBlockFrames),
      delay_(std::move(delay)),
      reverb_(std::move(reverb)),
      mod_(std::move(mod)),
      tone_(std::move(tone)),
      stutter_(std::move(stutter)),
      delaySendL_(maxBlockFrames, 0.0f),
      delaySendR_(maxBlockFrames, 0.0f),
      reverbSendL_(maxBlockFrames, 0.0f),
      reverbSendR_(maxBlockFrames, 0.0f),
      sidechainCurve_(maxBlockFrames, 0.0f) {}

std::expected<StereoMasterMixer, FxError> StereoMasterMixer::create(
    core::SampleRate sampleRate,
    std::size_t maxBlockFrames,
    std::size_t maxDelayFrames,
    std::size_t maxStutterFrames) {
    if (sampleRate.value() == 0u) return std::unexpected(FxError::InvalidSampleRate);
    if (maxBlockFrames == 0u) return std::unexpected(FxError::InvalidCapacity);
    auto d = StereoDelayFx::create(maxDelayFrames, DelayParams{DelayMode::PingPong, std::min<std::size_t>(441u, maxDelayFrames), 0.3f, 1.0f});
    if (!d) return std::unexpected(d.error());
    auto r = StereoReverbFx::create(sampleRate, ReverbParams{0.6f, 0.4f, 1.0f});
    if (!r) return std::unexpected(r.error());
    auto m = StereoModFx::create(sampleRate, ModFxParams{ModFxMode::Off, 0.8f, 0.5f, 0.2f, 0.4f});
    if (!m) return std::unexpected(m.error());
    auto t = ToneAndGritFx::create(sampleRate, ToneAndGritParams{});
    if (!t) return std::unexpected(t.error());
    auto s = LiveStutterFx::create(maxStutterFrames);
    if (!s) return std::unexpected(s.error());
    return StereoMasterMixer(sampleRate, maxBlockFrames, std::move(*d), std::move(*r),
                             std::move(*m), std::move(*t), std::move(*s));
}

void StereoMasterMixer::reset() noexcept {
    delay_.reset();
    reverb_.reset();
    mod_.reset();
    tone_.reset();
    stutter_.reset();
    sidechain_.reset();
    metronome_.reset();
}

std::expected<void, FxError> StereoMasterMixer::mixAndProcess(
    std::span<const StereoBusInput> buses,
    StereoBufferView masterOut) noexcept {
    if (masterOut.left.size() != masterOut.right.size() ||
        masterOut.left.size() > maxBlockFrames_) {
        return std::unexpected(FxError::BufferMismatch);
    }
    const std::size_t n = masterOut.left.size();
    for (const auto& b : buses) {
        if (b.left.size() < n || b.right.size() < n) return std::unexpected(FxError::BufferMismatch);
    }
    if (!validBusInputs(buses, n)) return std::unexpected(FxError::InvalidParameter);

    std::fill(masterOut.left.begin(), masterOut.left.end(), 0.0f);
    std::fill(masterOut.right.begin(), masterOut.right.end(), 0.0f);
    std::fill_n(delaySendL_.begin(), n, 0.0f);
    std::fill_n(delaySendR_.begin(), n, 0.0f);
    std::fill_n(reverbSendL_.begin(), n, 0.0f);
    std::fill_n(reverbSendR_.begin(), n, 0.0f);

    for (std::size_t i = 0; i < n; ++i) {
        sidechain_.advanceSample();
        sidechainCurve_[i] = sidechain_.currentDepth();
    }

    for (const auto& b : buses) {
        accumulateBus(b, sidechainCurve_.data(), masterOut,
                      delaySendL_.data(), delaySendR_.data(),
                      reverbSendL_.data(), reverbSendR_.data());
    }

    StereoBufferView dView{std::span<float>{delaySendL_.data(), n}, std::span<float>{delaySendR_.data(), n}};
    StereoBufferView rView{std::span<float>{reverbSendL_.data(), n}, std::span<float>{reverbSendR_.data(), n}};
    if (auto ok = delay_.processInPlace(dView); !ok) return ok;
    if (auto ok = reverb_.processInPlace(rView); !ok) return ok;

    simdAccumulateScaled(masterOut.left.data(), delaySendL_.data(), 1.0f, n);
    simdAccumulateScaled(masterOut.right.data(), delaySendR_.data(), 1.0f, n);
    simdAccumulateScaled(masterOut.left.data(), reverbSendL_.data(), 1.0f, n);
    simdAccumulateScaled(masterOut.right.data(), reverbSendR_.data(), 1.0f, n);

    if (metronome_.enabled()) {
        const double sr = static_cast<double>(sampleRate_.value());
        for (std::size_t i = 0; i < n; ++i) {
            const float click = metronome_.nextSample(sr);
            masterOut.left[i] += click;
            masterOut.right[i] += click;
        }
    }

    if (auto ok = mod_.processInPlace(masterOut); !ok) return ok;
    if (auto ok = tone_.processInPlace(masterOut); !ok) return ok;
    if (auto ok = stutter_.processInPlace(masterOut); !ok) return ok;

    if (masterGain_ != 1.0f) {
        for (std::size_t i = 0; i < n; ++i) {
            masterOut.left[i] *= masterGain_;
            masterOut.right[i] *= masterGain_;
        }
    }

    simdFastTanhClampInPlace(masterOut.left.data(), n);
    simdFastTanhClampInPlace(masterOut.right.data(), n);
    return {};
}

} // namespace deluge::audio
