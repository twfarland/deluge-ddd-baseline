// SPDX-License-Identifier: GPL-3.0-or-later
#include "fx_mixer.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

bool validDelay(const DelayParams& p, std::size_t maxFrames) noexcept {
    return (p.mode == DelayMode::Digital || p.mode == DelayMode::Analog || p.mode == DelayMode::PingPong) &&
           p.delayFrames >= 1u && p.delayFrames <= maxFrames &&
           std::isfinite(p.feedback) && p.feedback >= 0.0f && p.feedback <= 0.95f &&
           std::isfinite(p.mix) && p.mix >= 0.0f && p.mix <= 1.0f;
}

bool validModFx(const ModFxParams& p) noexcept {
    return static_cast<std::uint8_t>(p.mode) <= static_cast<std::uint8_t>(ModFxMode::Phaser) &&
           std::isfinite(p.rateHz) && p.rateHz >= 0.05f && p.rateHz <= 10.0f &&
           std::isfinite(p.depth) && p.depth >= 0.0f && p.depth <= 1.0f &&
           std::isfinite(p.feedback) && p.feedback >= 0.0f && p.feedback <= 0.85f &&
           std::isfinite(p.mix) && p.mix >= 0.0f && p.mix <= 1.0f;
}

bool validReverb(const ReverbParams& p) noexcept {
    return std::isfinite(p.roomSize) && p.roomSize >= 0.0f && p.roomSize <= 0.95f &&
           std::isfinite(p.damping) && p.damping >= 0.0f && p.damping <= 1.0f &&
           std::isfinite(p.wetMix) && p.wetMix >= 0.0f && p.wetMix <= 1.0f;
}

bool validTone(const ToneAndGritParams& p) noexcept {
    return std::isfinite(p.bassGain) && p.bassGain >= 0.0f && p.bassGain <= 2.0f &&
           std::isfinite(p.trebleGain) && p.trebleGain >= 0.0f && p.trebleGain <= 2.0f &&
           std::isfinite(p.saturationDrive) && p.saturationDrive >= 0.0f && p.saturationDrive <= 1.0f &&
           p.bitDepth >= 1u && p.bitDepth <= 16u &&
           p.decimateFactor >= 1u && p.decimateFactor <= 32u;
}

} // namespace

// --- StereoDelayFx ---

StereoDelayFx::StereoDelayFx(std::size_t maxDelay, DelayParams params)
    : bufL_(maxDelay, 0.0f), bufR_(maxDelay, 0.0f), params_(params) {}

std::expected<StereoDelayFx, FxError> StereoDelayFx::create(
    std::size_t maxDelayFrames, DelayParams params) {
    if (maxDelayFrames == 0u) return std::unexpected(FxError::InvalidCapacity);
    if (!validDelay(params, maxDelayFrames)) return std::unexpected(FxError::InvalidParameter);
    return StereoDelayFx(maxDelayFrames, params);
}

std::expected<void, FxError> StereoDelayFx::setParams(DelayParams params) noexcept {
    if (!validDelay(params, bufL_.size())) return std::unexpected(FxError::InvalidParameter);
    params_ = params;
    return {};
}

void StereoDelayFx::reset() noexcept {
    std::fill(bufL_.begin(), bufL_.end(), 0.0f);
    std::fill(bufR_.begin(), bufR_.end(), 0.0f);
    writePos_ = 0;
    lpStateL_ = 0.0f;
    lpStateR_ = 0.0f;
}

std::expected<void, FxError> StereoDelayFx::processInPlace(StereoBufferView io) noexcept {
    if (io.left.size() != io.right.size()) return std::unexpected(FxError::BufferMismatch);
    const std::size_t cap = bufL_.size();
    const std::size_t delay = params_.delayFrames;
    const float fb = params_.feedback;
    const float mix = params_.mix;

    for (std::size_t i = 0; i < io.left.size(); ++i) {
        const std::size_t readPos = (writePos_ + cap - (delay % cap)) % cap;
        const float dl = bufL_[readPos];
        const float dr = bufR_[readPos];
        const float inL = io.left[i];
        const float inR = io.right[i];

        float fbL = dl;
        float fbR = dr;
        if (params_.mode == DelayMode::Analog) {
            lpStateL_ += 0.35f * (dl - lpStateL_);
            lpStateR_ += 0.35f * (dr - lpStateR_);
            fbL = lpStateL_;
            fbR = lpStateR_;
        }

        if (params_.mode == DelayMode::PingPong) {
            bufL_[writePos_] = std::clamp(inL + fbR * fb, -2.0f, 2.0f);
            bufR_[writePos_] = std::clamp(inR + fbL * fb, -2.0f, 2.0f);
        } else {
            bufL_[writePos_] = std::clamp(inL + fbL * fb, -2.0f, 2.0f);
            bufR_[writePos_] = std::clamp(inR + fbR * fb, -2.0f, 2.0f);
        }

        io.left[i] = inL * (1.0f - mix) + dl * mix;
        io.right[i] = inR * (1.0f - mix) + dr * mix;
        writePos_ = (writePos_ + 1u) % cap;
    }
    return {};
}

// --- StereoModFx ---

StereoModFx::StereoModFx(core::SampleRate sr, ModFxParams params)
    : sampleRate_(sr), params_(params), delayL_(2048, 0.0f), delayR_(2048, 0.0f) {}

std::expected<StereoModFx, FxError> StereoModFx::create(
    core::SampleRate sampleRate, ModFxParams params) {
    if (sampleRate.value() == 0u) return std::unexpected(FxError::InvalidSampleRate);
    if (!validModFx(params)) return std::unexpected(FxError::InvalidParameter);
    return StereoModFx(sampleRate, params);
}

std::expected<void, FxError> StereoModFx::setParams(ModFxParams params) noexcept {
    if (!validModFx(params)) return std::unexpected(FxError::InvalidParameter);
    params_ = params;
    return {};
}

void StereoModFx::reset() noexcept {
    std::fill(delayL_.begin(), delayL_.end(), 0.0f);
    std::fill(delayR_.begin(), delayR_.end(), 0.0f);
    writePos_ = 0;
    lfoPhase_ = 0.0;
    apL_.fill(0.0f);
    apR_.fill(0.0f);
    phaserFbL_ = 0.0f;
    phaserFbR_ = 0.0f;
}

std::expected<void, FxError> StereoModFx::processInPlace(StereoBufferView io) noexcept {
    if (io.left.size() != io.right.size()) return std::unexpected(FxError::BufferMismatch);
    if (params_.mode == ModFxMode::Off) return {};

    const double sr = static_cast<double>(sampleRate_.value());
    const double lfoInc = static_cast<double>(params_.rateHz) / sr;
    const std::size_t cap = delayL_.size();

    for (std::size_t i = 0; i < io.left.size(); ++i) {
        const float lfoL = static_cast<float>(0.5 + 0.5 * std::sin(kTwoPi * lfoPhase_));
        const float lfoR = static_cast<float>(0.5 + 0.5 * std::cos(kTwoPi * lfoPhase_));
        lfoPhase_ += lfoInc;
        lfoPhase_ -= std::floor(lfoPhase_);

        const float inL = io.left[i];
        const float inR = io.right[i];

        if (params_.mode == ModFxMode::Phaser) {
            const float aL = 0.15f + 0.65f * lfoL * params_.depth;
            const float aR = 0.15f + 0.65f * lfoR * params_.depth;
            float xL = inL + phaserFbL_ * params_.feedback;
            float xR = inR + phaserFbR_ * params_.feedback;
            for (std::size_t s = 0; s < 4; ++s) {
                const float yL = -aL * xL + apL_[s];
                apL_[s] = xL + aL * yL;
                xL = yL;
                const float yR = -aR * xR + apR_[s];
                apR_[s] = xR + aR * yR;
                xR = yR;
            }
            phaserFbL_ = std::clamp(xL, -2.0f, 2.0f);
            phaserFbR_ = std::clamp(xR, -2.0f, 2.0f);
            io.left[i] = inL * (1.0f - params_.mix) + xL * params_.mix;
            io.right[i] = inR * (1.0f - params_.mix) + xR * params_.mix;
        } else {
            const float baseMs = (params_.mode == ModFxMode::Chorus) ? 12.0f : 1.5f;
            const float modMs = (params_.mode == ModFxMode::Chorus) ? 6.0f : 3.5f;
            const float dL = std::clamp((baseMs + modMs * lfoL * params_.depth) * static_cast<float>(sr) / 1000.0f,
                                        1.0f, static_cast<float>(cap - 2u));
            const float dR = std::clamp((baseMs + modMs * lfoR * params_.depth) * static_cast<float>(sr) / 1000.0f,
                                        1.0f, static_cast<float>(cap - 2u));

            const auto readInterp = [&](const std::vector<float>& buf, float d) noexcept {
                const std::size_t dInt = static_cast<std::size_t>(d);
                const float frac = d - static_cast<float>(dInt);
                const std::size_t p0 = (writePos_ + cap - dInt) % cap;
                const std::size_t p1 = (p0 + cap - 1u) % cap;
                return buf[p0] + (buf[p1] - buf[p0]) * frac;
            };

            const float wetL = readInterp(delayL_, dL);
            const float wetR = readInterp(delayR_, dR);
            const float fb = (params_.mode == ModFxMode::Flanger) ? params_.feedback : 0.0f;
            delayL_[writePos_] = std::clamp(inL + wetL * fb, -2.0f, 2.0f);
            delayR_[writePos_] = std::clamp(inR + wetR * fb, -2.0f, 2.0f);
            io.left[i] = inL * (1.0f - params_.mix) + wetL * params_.mix;
            io.right[i] = inR * (1.0f - params_.mix) + wetR * params_.mix;
            writePos_ = (writePos_ + 1u) % cap;
        }
    }
    return {};
}

// --- StereoReverbFx ---

StereoReverbFx::StereoReverbFx(core::SampleRate sr, ReverbParams params)
    : params_(params) {
    const double scale = static_cast<double>(sr.value()) / 44100.0;
    constexpr std::array<std::size_t, 4> kCombBase{1116, 1188, 1277, 1356};
    constexpr std::array<std::size_t, 2> kApBase{556, 441};
    constexpr std::size_t kStereoSpread = 23;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t lenL = std::max<std::size_t>(16u, static_cast<std::size_t>(static_cast<double>(kCombBase[i]) * scale));
        const std::size_t lenR = std::max<std::size_t>(16u, static_cast<std::size_t>(static_cast<double>(kCombBase[i] + kStereoSpread) * scale));
        combsL_[i].buf.assign(lenL, 0.0f);
        combsR_[i].buf.assign(lenR, 0.0f);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const std::size_t lenL = std::max<std::size_t>(8u, static_cast<std::size_t>(static_cast<double>(kApBase[i]) * scale));
        const std::size_t lenR = std::max<std::size_t>(8u, static_cast<std::size_t>(static_cast<double>(kApBase[i] + kStereoSpread) * scale));
        allpassL_[i].buf.assign(lenL, 0.0f);
        allpassR_[i].buf.assign(lenR, 0.0f);
    }
}

std::expected<StereoReverbFx, FxError> StereoReverbFx::create(
    core::SampleRate sampleRate, ReverbParams params) {
    if (sampleRate.value() == 0u) return std::unexpected(FxError::InvalidSampleRate);
    if (!validReverb(params)) return std::unexpected(FxError::InvalidParameter);
    return StereoReverbFx(sampleRate, params);
}

std::expected<void, FxError> StereoReverbFx::setParams(ReverbParams params) noexcept {
    if (!validReverb(params)) return std::unexpected(FxError::InvalidParameter);
    params_ = params;
    return {};
}

void StereoReverbFx::reset() noexcept {
    for (auto& c : combsL_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.idx = 0; c.filterStore = 0.0f; }
    for (auto& c : combsR_) { std::fill(c.buf.begin(), c.buf.end(), 0.0f); c.idx = 0; c.filterStore = 0.0f; }
    for (auto& a : allpassL_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.idx = 0; }
    for (auto& a : allpassR_) { std::fill(a.buf.begin(), a.buf.end(), 0.0f); a.idx = 0; }
}

float StereoReverbFx::processComb(Comb& c, float in, float feedback, float damp) noexcept {
    const float out = c.buf[c.idx];
    c.filterStore = out * (1.0f - damp) + c.filterStore * damp;
    c.buf[c.idx] = std::clamp(in + c.filterStore * feedback, -2.0f, 2.0f);
    c.idx = (c.idx + 1u) % c.buf.size();
    return out;
}

float StereoReverbFx::processAllpass(Allpass& a, float in) noexcept {
    const float bufOut = a.buf[a.idx];
    const float out = -in + bufOut;
    a.buf[a.idx] = std::clamp(in + bufOut * 0.5f, -2.0f, 2.0f);
    a.idx = (a.idx + 1u) % a.buf.size();
    return out;
}

std::expected<void, FxError> StereoReverbFx::processInPlace(StereoBufferView io) noexcept {
    if (io.left.size() != io.right.size()) return std::unexpected(FxError::BufferMismatch);
    const float fb = 0.5f + 0.45f * params_.roomSize;
    const float damp = params_.damping * 0.6f;
    const float wet = params_.wetMix;

    for (std::size_t i = 0; i < io.left.size(); ++i) {
        const float monoIn = 0.25f * (io.left[i] + io.right[i]);
        float outL = 0.0f;
        float outR = 0.0f;
        for (std::size_t c = 0; c < 4; ++c) {
            outL += processComb(combsL_[c], monoIn, fb, damp);
            outR += processComb(combsR_[c], monoIn, fb, damp);
        }
        for (std::size_t a = 0; a < 2; ++a) {
            outL = processAllpass(allpassL_[a], outL);
            outR = processAllpass(allpassR_[a], outR);
        }
        io.left[i] = io.left[i] * (1.0f - wet) + (outL * 0.35f) * wet;
        io.right[i] = io.right[i] * (1.0f - wet) + (outR * 0.35f) * wet;
    }
    return {};
}

// --- ToneAndGritFx ---

ToneAndGritFx::ToneAndGritFx(core::SampleRate sr, ToneAndGritParams params) noexcept
    : sampleRate_(sr), params_(params) {
    const float srf = static_cast<float>(sr.value());
    lowCoeff_ = std::clamp(1.0f - std::exp(-static_cast<float>(kTwoPi) * 200.0f / srf), 0.001f, 0.5f);
    highCoeff_ = std::clamp(1.0f - std::exp(-static_cast<float>(kTwoPi) * 3000.0f / srf), 0.01f, 0.9f);
}

std::expected<ToneAndGritFx, FxError> ToneAndGritFx::create(
    core::SampleRate sampleRate, ToneAndGritParams params) {
    if (sampleRate.value() == 0u) return std::unexpected(FxError::InvalidSampleRate);
    if (!validTone(params)) return std::unexpected(FxError::InvalidParameter);
    return ToneAndGritFx(sampleRate, params);
}

std::expected<void, FxError> ToneAndGritFx::setParams(ToneAndGritParams params) noexcept {
    if (!validTone(params)) return std::unexpected(FxError::InvalidParameter);
    params_ = params;
    return {};
}

void ToneAndGritFx::reset() noexcept {
    lpL_ = lpR_ = hpLpL_ = hpLpR_ = 0.0f;
    holdCounter_ = 0;
    heldL_ = heldR_ = 0.0f;
}

std::expected<void, FxError> ToneAndGritFx::processInPlace(StereoBufferView io) noexcept {
    if (io.left.size() != io.right.size()) return std::unexpected(FxError::BufferMismatch);
    const float drive = 1.0f + params_.saturationDrive * 5.0f;
    const float steps = static_cast<float>(1u << params_.bitDepth);

    for (std::size_t i = 0; i < io.left.size(); ++i) {
        if (holdCounter_ == 0u) {
            heldL_ = io.left[i];
            heldR_ = io.right[i];
        }
        holdCounter_ = static_cast<std::uint8_t>((holdCounter_ + 1u) % params_.decimateFactor);
        float xL = heldL_;
        float xR = heldR_;

        if (params_.bitDepth < 16u) {
            xL = std::round(xL * steps) / steps;
            xR = std::round(xR * steps) / steps;
        }
        if (params_.saturationDrive > 0.0f) {
            xL = std::tanh(xL * drive);
            xR = std::tanh(xR * drive);
        }

        // 2-band bass/treble EQ
        lpL_ += lowCoeff_ * (xL - lpL_);
        lpR_ += lowCoeff_ * (xR - lpR_);
        hpLpL_ += highCoeff_ * (xL - hpLpL_);
        hpLpR_ += highCoeff_ * (xR - hpLpR_);

        const float highL = xL - hpLpL_;
        const float highR = xR - hpLpR_;
        const float midL = hpLpL_ - lpL_;
        const float midR = hpLpR_ - lpR_;

        io.left[i] = lpL_ * params_.bassGain + midL + highL * params_.trebleGain;
        io.right[i] = lpR_ * params_.bassGain + midR + highR * params_.trebleGain;
    }
    return {};
}

// --- LiveStutterFx ---

LiveStutterFx::LiveStutterFx(std::size_t maxFrames)
    : bufL_(maxFrames, 0.0f), bufR_(maxFrames, 0.0f) {}

std::expected<LiveStutterFx, FxError> LiveStutterFx::create(std::size_t maxStutterFrames) {
    if (maxStutterFrames == 0u) return std::unexpected(FxError::InvalidCapacity);
    return LiveStutterFx(maxStutterFrames);
}

std::expected<void, FxError> LiveStutterFx::engage(std::size_t loopFrames) noexcept {
    if (loopFrames == 0u || loopFrames > bufL_.size()) {
        return std::unexpected(FxError::InvalidParameter);
    }
    engaged_ = true;
    capturing_ = true;
    loopFrames_ = loopFrames;
    pos_ = 0;
    return {};
}

void LiveStutterFx::disengage() noexcept {
    engaged_ = false;
    capturing_ = false;
    pos_ = 0;
}

void LiveStutterFx::reset() noexcept {
    std::fill(bufL_.begin(), bufL_.end(), 0.0f);
    std::fill(bufR_.begin(), bufR_.end(), 0.0f);
    disengage();
}

std::expected<void, FxError> LiveStutterFx::processInPlace(StereoBufferView io) noexcept {
    if (io.left.size() != io.right.size()) return std::unexpected(FxError::BufferMismatch);
    if (!engaged_) return {};
    for (std::size_t i = 0; i < io.left.size(); ++i) {
        if (capturing_) {
            bufL_[pos_] = io.left[i];
            bufR_[pos_] = io.right[i];
            if (++pos_ >= loopFrames_) {
                capturing_ = false;
                pos_ = 0;
            }
        } else {
            io.left[i] = bufL_[pos_];
            io.right[i] = bufR_[pos_];
            pos_ = (pos_ + 1u) % loopFrames_;
        }
    }
    return {};
}

// --- SidechainDuckFx & MetronomeClickFx ---

void SidechainDuckFx::setParams(SidechainParams p) noexcept {
    p.attackFrames = std::clamp<std::uint32_t>(p.attackFrames, 1u, 44100u);
    p.releaseFrames = std::clamp<std::uint32_t>(p.releaseFrames, 1u, 176400u);
    p.shape = std::clamp(p.shape, 0.0f, 1.0f);
    params_ = p;
}

void SidechainDuckFx::trigger() noexcept {
    active_ = true;
    inAttack_ = true;
    stagePos_ = 0u;
}

void SidechainDuckFx::advanceSample() noexcept {
    if (!active_) {
        duckDepth_ = 0.0f;
        return;
    }
    if (inAttack_) {
        duckDepth_ = std::clamp(
            static_cast<float>(++stagePos_) / static_cast<float>(params_.attackFrames), 0.0f, 1.0f);
        if (stagePos_ >= params_.attackFrames) {
            inAttack_ = false;
            stagePos_ = 0u;
        }
    } else {
        const float t = std::clamp(
            static_cast<float>(++stagePos_) / static_cast<float>(params_.releaseFrames), 0.0f, 1.0f);
        const float curved = std::pow(1.0f - t, 0.5f + params_.shape * 2.5f);
        duckDepth_ = curved;
        if (stagePos_ >= params_.releaseFrames) {
            active_ = false;
            duckDepth_ = 0.0f;
        }
    }
}

float SidechainDuckFx::nextGainForSend(float sendAmount) noexcept {
    const float s = std::clamp(sendAmount, 0.0f, 1.0f);
    return std::clamp(1.0f - duckDepth_ * s, 0.05f, 1.0f);
}

void SidechainDuckFx::reset() noexcept {
    active_ = false;
    inAttack_ = false;
    stagePos_ = 0u;
    duckDepth_ = 0.0f;
}

void MetronomeClickFx::trigger(bool accented) noexcept {
    if (!enabled_) return;
    remainingFrames_ = accented ? 440u : 280u;
    phase_ = 0.0;
    freqHz_ = accented ? 1760.0 : 1100.0;
    gain_ = accented ? 0.30f : 0.18f;
}

float MetronomeClickFx::nextSample(double sampleRate) noexcept {
    if (!enabled_ || remainingFrames_ == 0u || sampleRate <= 0.0) return 0.0f;
    const float env = static_cast<float>(remainingFrames_) / 440.0f;
    const float s = static_cast<float>(std::sin(kTwoPi * phase_)) * gain_ * std::min(1.0f, env);
    phase_ += freqHz_ / sampleRate;
    phase_ -= std::floor(phase_);
    --remainingFrames_;
    return s;
}

void MetronomeClickFx::reset() noexcept {
    remainingFrames_ = 0u;
    phase_ = 0.0;
}

// --- StereoMasterMixer ---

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
      reverbSendR_(maxBlockFrames, 0.0f) {}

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
        if (!std::isfinite(b.gain) || b.gain < 0.0f || b.gain > 2.0f ||
            !std::isfinite(b.pan) || b.pan < -1.0f || b.pan > 1.0f ||
            !std::isfinite(b.delaySend) || b.delaySend < 0.0f || b.delaySend > 1.0f ||
            !std::isfinite(b.reverbSend) || b.reverbSend < 0.0f || b.reverbSend > 1.0f ||
            !std::isfinite(b.sidechainSend) || b.sidechainSend < 0.0f || b.sidechainSend > 1.0f) {
            return std::unexpected(FxError::InvalidParameter);
        }
    }

    std::fill(masterOut.left.begin(), masterOut.left.end(), 0.0f);
    std::fill(masterOut.right.begin(), masterOut.right.end(), 0.0f);
    std::fill_n(delaySendL_.begin(), n, 0.0f);
    std::fill_n(delaySendR_.begin(), n, 0.0f);
    std::fill_n(reverbSendL_.begin(), n, 0.0f);
    std::fill_n(reverbSendR_.begin(), n, 0.0f);

    for (std::size_t i = 0; i < n; ++i) {
        sidechain_.advanceSample();
        for (const auto& b : buses) {
            const float duck = sidechain_.nextGainForSend(b.sidechainSend);
            const float panL = std::sqrt(0.5f * (1.0f - b.pan)) * b.gain * duck;
            const float panR = std::sqrt(0.5f * (1.0f + b.pan)) * b.gain * duck;
            const float l = b.left[i] * panL;
            const float r = b.right[i] * panR;
            masterOut.left[i] += l;
            masterOut.right[i] += r;
            delaySendL_[i] += l * b.delaySend;
            delaySendR_[i] += r * b.delaySend;
            reverbSendL_[i] += l * b.reverbSend;
            reverbSendR_[i] += r * b.reverbSend;
        }
    }

    StereoBufferView dView{std::span<float>{delaySendL_.data(), n}, std::span<float>{delaySendR_.data(), n}};
    StereoBufferView rView{std::span<float>{reverbSendL_.data(), n}, std::span<float>{reverbSendR_.data(), n}};
    if (auto ok = delay_.processInPlace(dView); !ok) return ok;
    if (auto ok = reverb_.processInPlace(rView); !ok) return ok;
    const double sr = static_cast<double>(sampleRate_.value());
    for (std::size_t i = 0; i < n; ++i) {
        const float click = metronome_.nextSample(sr);
        masterOut.left[i] += delaySendL_[i] + reverbSendL_[i] + click;
        masterOut.right[i] += delaySendR_[i] + reverbSendR_[i] + click;
    }

    if (auto ok = mod_.processInPlace(masterOut); !ok) return ok;
    if (auto ok = tone_.processInPlace(masterOut); !ok) return ok;
    if (auto ok = stutter_.processInPlace(masterOut); !ok) return ok;

    for (std::size_t i = 0; i < n; ++i) {
        masterOut.left[i] = std::clamp(std::tanh(masterOut.left[i]), -1.0f, 1.0f);
        masterOut.right[i] = std::clamp(std::tanh(masterOut.right[i]), -1.0f, 1.0f);
    }
    return {};
}

} // namespace deluge::audio
