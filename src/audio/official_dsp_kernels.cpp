// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_dsp_kernels.hpp"
#include <algorithm>

namespace deluge::audio::official {
namespace {

q31_t nextNoiseQ31(std::uint32_t& rng) noexcept {
    if (rng == 0u) rng = 0x6D2B79F5u;
    std::uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x;
    return static_cast<q31_t>(x);
}

bool isVolumeParam(OfficialParamId p) noexcept {
    return static_cast<std::uint8_t>(p) <= static_cast<std::uint8_t>(OfficialParamId::ReverbAmount);
}

bool isLinearParam(OfficialParamId p) noexcept {
    const auto u = static_cast<std::uint8_t>(p);
    return u >= static_cast<std::uint8_t>(OfficialParamId::LpfResonance) &&
           u <= static_cast<std::uint8_t>(OfficialParamId::Carrier2Feedback);
}

bool isHybridParam(OfficialParamId p) noexcept {
    const auto u = static_cast<std::uint8_t>(p);
    return u >= static_cast<std::uint8_t>(OfficialParamId::Pan) &&
           u <= static_cast<std::uint8_t>(OfficialParamId::OscBPhaseWidth);
}

bool isDecayOrReleaseParam(OfficialParamId p) noexcept {
    return p == OfficialParamId::Env1Decay || p == OfficialParamId::Env1Release ||
           p == OfficialParamId::Env2Decay || p == OfficialParamId::Env2Release;
}

bool isAttackParam(OfficialParamId p) noexcept {
    return p == OfficialParamId::Env1Attack || p == OfficialParamId::Env2Attack;
}

bool isPitchParam(OfficialParamId p) noexcept {
    return p == OfficialParamId::Pitch || p == OfficialParamId::OscAPitch ||
           p == OfficialParamId::OscBPitch || p == OfficialParamId::Mod1Pitch ||
           p == OfficialParamId::Mod2Pitch;
}

// Official PatchCableSet::getModifiedPatchCableAmount: squares pitch cables for fine vibrato resolution.
q31_t modifiedExpCableAmount(OfficialParamId dst, q31_t amount) noexcept {
    if (!isPitchParam(dst)) return amount;
    q31_t out = (amount >> 15) * (amount >> 16);
    if (amount < 0) out = -out;
    if (dst == OfficialParamId::Pitch) out = mul32x32Rshift32Rounded(out, 1518500250) << 1;
    return out;
}

} // namespace

// --- OfficialEnvelope ---

q31_t OfficialEnvelope::render(
    std::uint32_t numSamples, std::uint32_t attackRate, std::uint32_t decayRate,
    q31_t sustainQ31, std::uint32_t releaseRate) noexcept {
    const q31_t clampedSustain = std::clamp<q31_t>(sustainQ31, 0, kOneQ31);
    const auto toBipolar = [](q31_t unipolar) noexcept -> q31_t {
        return static_cast<q31_t>((static_cast<std::int64_t>(unipolar) - 1073741824LL) << 1);
    };
    if (stage == OfficialEnvStage::Attack) {
        const std::uint64_t nextPos = static_cast<std::uint64_t>(pos) +
                                      static_cast<std::uint64_t>(std::max<std::uint32_t>(1u, attackRate)) * numSamples;
        if (nextPos >= 8388608ULL) {
            pos = 0u;
            stage = OfficialEnvStage::Decay;
        } else {
            pos = static_cast<std::uint32_t>(nextPos);
            lastValue = std::max<q31_t>(1, kOneQ31 - getDecay4(pos));
            return toBipolar(lastValue);
        }
    }
    if (stage == OfficialEnvStage::Decay) {
        const q31_t decayCurve = getDecay8(pos);
        lastValue = addSaturate(clampedSustain, mul32x32Rshift32(decayCurve, kOneQ31 - clampedSustain) << 1);
        const std::uint64_t nextPos = static_cast<std::uint64_t>(pos) +
                                      static_cast<std::uint64_t>(std::max<std::uint32_t>(1u, decayRate)) * numSamples;
        if (nextPos >= 8388608ULL) {
            pos = 8388608u;
            stage = OfficialEnvStage::Sustain;
        } else {
            pos = static_cast<std::uint32_t>(nextPos);
        }
        return toBipolar(lastValue);
    }
    if (stage == OfficialEnvStage::Sustain) {
        lastValue = clampedSustain;
        if (clampedSustain == 0) stage = OfficialEnvStage::Off;
        return toBipolar(lastValue);
    }
    if (stage == OfficialEnvStage::Release) {
        const std::uint64_t nextPos = static_cast<std::uint64_t>(pos) +
                                      static_cast<std::uint64_t>(std::max<std::uint32_t>(1u, releaseRate)) * numSamples;
        if (nextPos >= 8388608ULL) {
            stage = OfficialEnvStage::Off;
            lastValue = 0;
            return -2147483647 - 1;
        }
        pos = static_cast<std::uint32_t>(nextPos);
        lastValue = mul32x32Rshift32(releaseStartValue, getDecay8(pos)) << 1;
        return toBipolar(lastValue);
    }
    lastValue = 0;
    return -2147483647 - 1;
}

// --- OfficialLpLadder ---

void OfficialLpLadder::reset() noexcept {
    s1_.reset(); s2_.reset(); s3_.reset(); s4_.reset();
    noiseLast_ = 0;
}

float OfficialLpLadder::setConfig(q31_t lpfFrequency, q31_t lpfResonance, OfficialLpfMode mode) noexcept {
    mode_ = mode;
    if (mode_ == OfficialLpfMode::Off) return 1.0f;
    tannedFrequency_ = instantTan(lshiftAndSaturate<5>(std::max<q31_t>(lpfFrequency, 0)));
    divideBy1PlusTan_ = static_cast<q31_t>(
        288230376151711744.0 / static_cast<double>(kOneQ16 + (tannedFrequency_ >> 1)));
    const q31_t fc = mul32x32Rshift32Rounded(tannedFrequency_, divideBy1PlusTan_) << 4;
    moveability_ = std::max<q31_t>(fc, 4317840);

    if (mode_ == OfficialLpfMode::Transistor24dBDrive) {
        const q31_t resLim = std::clamp<q31_t>(lpfResonance, 0, 500000000);
        processedResonance_ = std::clamp<q31_t>(resLim << 2, 0, 1850000000);
    } else {
        const q31_t resClamped = std::clamp<q31_t>(lpfResonance, 0, 510000000);
        q31_t res = kOneQ31 - (resClamped << 2);
        res = mul32x32Rshift32Rounded(res, res) << 1;
        processedResonance_ = kOneQ31 - res;
    }

    if (mode_ == OfficialLpfMode::Transistor12dB) {
        const q31_t movNeg = moveability_ - 1073741824;
        lpf2Fb_ = mul32x32Rshift32Rounded(movNeg, divideBy1PlusTan_) << 1;
        lpf1Fb_ = mul32x32Rshift32Rounded(lpf2Fb_, moveability_) << 1;
        const q31_t m2 = mul32x32Rshift32Rounded(moveability_, moveability_);
        const q31_t mNegM2 = mul32x32Rshift32Rounded(movNeg, m2);
        const double denom = std::max(1000000.0, 67108864.0 + static_cast<double>(mul32x32Rshift32Rounded(processedResonance_, mNegM2)));
        divideByTotal_ = static_cast<q31_t>(std::clamp(72057594037927936.0 / denom, 0.0, 2147483520.0));
    } else {
        lpf3Fb_ = mul32x32Rshift32Rounded(divideBy1PlusTan_, moveability_);
        lpf2Fb_ = mul32x32Rshift32Rounded(lpf3Fb_, moveability_) << 1;
        lpf1Fb_ = mul32x32Rshift32Rounded(lpf2Fb_, moveability_) << 1;
        const q31_t m1 = mul32x32Rshift32Rounded(moveability_, processedResonance_);
        const q31_t m2 = mul32x32Rshift32Rounded(moveability_, m1);
        const q31_t m3 = mul32x32Rshift32Rounded(moveability_, m2);
        const q31_t m4 = mul32x32Rshift32Rounded(moveability_, m3);
        const double denom = std::max(1000000.0, 67108864.0 + static_cast<double>(m4));
        divideByTotal_ = static_cast<q31_t>(std::clamp(72057594037927936.0 / denom, 0.0, 2147483520.0));
    }
    if (mode_ != OfficialLpfMode::Transistor24dBDrive) {
        if (tannedFrequency_ <= 304587486) {
            processedResonance_ = mul32x32Rshift32Rounded(processedResonance_, 1150000000) << 1;
        } else {
            processedResonance_ >>= 1;
        }
        // Official lpladder.cpp:156-161 resonance gain compensation (1.0x at 0 res -> up to ~2.9x at max res)
        q31_t a = 536870912 - std::clamp<q31_t>(lpfResonance, 0, 536870911);
        a = mul32x32Rshift32(a, a) << 3;
        a = 536870912 - a;
        return std::clamp(static_cast<float>(268435456 + a) * (1.0f / 268435456.0f), 1.0f, 3.0f);
    }
    return 0.8f; // Official lpladder.cpp:166 24dBDrive trim
}

q31_t OfficialLpLadder::scaleInput(q31_t input, q31_t feedbacksSum) const noexcept {
    const q31_t fbScaled = lshiftAndSaturate<3>(mul32x32Rshift32Rounded(feedbacksSum, processedResonance_));
    const q31_t temp = lshiftAndSaturate<2>(mul32x32Rshift32Rounded(addSaturate(input, -fbScaled), divideByTotal_));
    return (processedResonance_ > 510000000) ? getTanH(temp, 2) : temp;
}

q31_t OfficialLpLadder::do12dB(q31_t input, q31_t noisyM) noexcept {
    const q31_t fb = addSaturate(
        addSaturate(s1_.getFeedbackOutput(lpf1Fb_), s2_.getFeedbackOutput(lpf2Fb_)),
        s3_.getFeedbackOutput(divideBy1PlusTan_));
    const q31_t x = scaleInput(input, fb);
    return lshiftAndSaturate<1>(s3_.doAPF(s2_.doFilter(s1_.doFilter(x, noisyM), noisyM), noisyM));
}

q31_t OfficialLpLadder::do24dB(q31_t input, q31_t noisyM) noexcept {
    const q31_t fbRaw = addSaturate(
        addSaturate(s1_.getFeedbackOutputNoShift(lpf1Fb_), s2_.getFeedbackOutputNoShift(lpf2Fb_)),
        addSaturate(s3_.getFeedbackOutputNoShift(lpf3Fb_), s4_.getFeedbackOutputNoShift(divideBy1PlusTan_)));
    const q31_t x = scaleInput(input, lshiftAndSaturate<2>(fbRaw));
    return lshiftAndSaturate<1>(
        s4_.doFilter(s3_.doFilter(s2_.doFilter(s1_.doFilter(x, noisyM), noisyM), noisyM), noisyM));
}

q31_t OfficialLpLadder::doDrive(q31_t input, q31_t noisyM) noexcept {
    const q31_t fbRaw = addSaturate(
        addSaturate(s1_.getFeedbackOutputNoShift(lpf1Fb_), s2_.getFeedbackOutputNoShift(lpf2Fb_)),
        addSaturate(s3_.getFeedbackOutputNoShift(lpf3Fb_), s4_.getFeedbackOutputNoShift(divideBy1PlusTan_)));
    const q31_t fbSat = getTanH(lshiftAndSaturate<2>(fbRaw), 7);
    const q31_t x = scaleInput(input, fbSat);
    const q31_t out = lshiftAndSaturate<1>(
        s4_.doFilter(s3_.doFilter(s2_.doFilter(s1_.doFilter(x, noisyM), noisyM), noisyM), noisyM));
    return getTanH(out, 4);
}

q31_t OfficialLpLadder::processSample(q31_t input, std::uint32_t& noiseRng) noexcept {
    if (mode_ == OfficialLpfMode::Off) return input;
    const q31_t noise = nextNoiseQ31(noiseRng) >> 2;
    noiseLast_ += (noise - noiseLast_) >> 7;
    const q31_t noisyM = std::max<q31_t>(100000, moveability_ + mul32x32Rshift32(moveability_, noiseLast_));
    if (mode_ == OfficialLpfMode::Transistor12dB) return do12dB(input, noisyM);
    if (mode_ == OfficialLpfMode::Transistor24dBDrive) return doDrive(input, noisyM);
    return do24dB(input, noisyM);
}

// --- OfficialHpLadder ---

void OfficialHpLadder::reset() noexcept {
    hpf1_.reset(); hpf3_.reset(); lpf1_.reset();
}

float OfficialHpLadder::setConfig(q31_t hpfFrequency, q31_t hpfResonance) noexcept {
    const q31_t tanned = instantTan(lshiftAndSaturate<5>(std::max<q31_t>(hpfFrequency, 0)));
    const q31_t div1PlusTan = static_cast<q31_t>(
        288230376151711744.0 / static_cast<double>(kOneQ16 + (tanned >> 1)));
    fc_ = mul32x32Rshift32Rounded(tanned, div1PlusTan) << 4;

    const q31_t resClamped = std::clamp<q31_t>(hpfResonance, 0, 536870911);
    q31_t res = kOneQ31 - (resClamped << 2);
    res = mul32x32Rshift32Rounded(res, res) << 1;
    const q31_t unaltered = std::max<q31_t>(kOneQ31 - res, 134217728);
    hpfProcessedRes_ = mul32x32Rshift32(unaltered, 1200000000) << 1;
    hpfDivideByRes_ = static_cast<q31_t>(
        std::clamp(2147483648.0 / std::max(1.0, static_cast<double>(hpfProcessedRes_ >> 23)), 0.0, 2147483520.0));

    const q31_t mRes = mul32x32Rshift32(unaltered, fc_);
    const q31_t m2Res = mul32x32Rshift32(mRes, fc_);
    hpfHPF3Fb_ = -mul32x32Rshift32Rounded(fc_, div1PlusTan);
    hpfLPF1Fb_ = div1PlusTan >> 1;
    const double denom = std::max(1000000.0, 268435456.0 - static_cast<double>(mRes >> 1) + static_cast<double>(m2Res));
    divideByTotal_ = static_cast<q31_t>(
        std::clamp(static_cast<double>(hpfProcessedRes_) * 67108864.0 / denom, 0.0, 2147483520.0));

    // Official hpladder.cpp:54-60 high-resonance volume cut
    const q31_t rawRes = std::min<q31_t>(std::max<q31_t>(hpfResonance, 0), kOneQ31 >> 2) << 2;
    q31_t sq = mul32x32Rshift32(rawRes, rawRes) << 1;
    sq = (mul32x32Rshift32(sq, sq) >> 4) * 19;
    return std::clamp(static_cast<float>(kOneQ31 - sq) * (1.0f / 2147483648.0f), 0.25f, 1.0f);
}

q31_t OfficialHpLadder::processSample(q31_t input) noexcept {
    const q31_t firstHpf = addSaturate(input, -hpf1_.doFilter(input, fc_));
    const q31_t fb = addSaturate(hpf3_.getFeedbackOutput(hpfHPF3Fb_), lpf1_.getFeedbackOutput(hpfLPF1Fb_));
    q31_t a = lshiftAndSaturate<5>(mul32x32Rshift32Rounded(divideByTotal_, addSaturate(firstHpf, fb)));
    if (hpfProcessedRes_ > 750000000) a = getTanH(a, 2);
    (void)lpf1_.doFilter(addSaturate(a, -hpf3_.doFilter(a, fc_)), fc_);
    return lshiftAndSaturate<7>(mul32x32Rshift32Rounded(a, hpfDivideByRes_));
}

// --- OfficialPatchState & OfficialPatcher ---

OfficialPatchState::OfficialPatchState() noexcept { setDefaultOfficialPreset(); }

void OfficialPatchState::setDefaultOfficialPreset() noexcept {
    presetValues.fill(-2147483647 - 1); // 0x80000000 default off for volumes/amounts
    presetValues[static_cast<std::size_t>(OfficialParamId::Volume)] = 0; // LOCAL_VOLUME neutral 1.0x (velocity/aftertouch cables)
    presetValues[static_cast<std::size_t>(OfficialParamId::GlobalVolumePostFx)] = 0x4CCCCCA8; // XML <soundParams volume="...">
    presetValues[static_cast<std::size_t>(OfficialParamId::OscAVolume)] = kOneQ31;
    presetValues[static_cast<std::size_t>(OfficialParamId::VolumePostReverbSend)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::Pan)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::OscAPhaseWidth)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::OscBPhaseWidth)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::LpfFreq)] = kOneQ31;
    presetValues[static_cast<std::size_t>(OfficialParamId::Pitch)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::OscAPitch)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::OscBPitch)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::Mod1Pitch)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::Mod2Pitch)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::Env1Sustain)] = kOneQ31;
    presetValues[static_cast<std::size_t>(OfficialParamId::Env2Sustain)] = kOneQ31;
    presetValues[static_cast<std::size_t>(OfficialParamId::Lfo1Rate)] = 0;
    presetValues[static_cast<std::size_t>(OfficialParamId::Lfo2Rate)] = 0;
    cableCount = 0u;
}

void OfficialPatchState::addCable(OfficialPatchSource src, OfficialParamId dst, q31_t amount) noexcept {
    if (cableCount < kMaxOfficialCables) cables[cableCount++] = {src, dst, amount};
}

void evaluateOfficialPatcher(
    const OfficialPatchState& state,
    const std::array<q31_t, kOfficialSourceCount>& sources,
    std::array<q31_t, kOfficialParamCount>& outFinalValues) noexcept {
    for (std::size_t i = 0; i < kOfficialParamCount; ++i) {
        const auto pid = static_cast<OfficialParamId>(i);
        const q31_t preset = state.presetValues[i];
        const q31_t neutral = officialParamNeutral(pid);
        const q31_t range = officialParamRange(pid);

        if (isVolumeParam(pid) || isLinearParam(pid)) {
            q31_t running = cableToLinear(536870912, preset, range);
            for (std::size_t c = 0; c < state.cableCount; ++c) {
                if (state.cables[c].destination == pid) {
                    const q31_t sv = sources[static_cast<std::size_t>(state.cables[c].source)];
                    running = cableToLinear(running, sv, state.cables[c].amount);
                }
            }
            const q31_t combo = running - 536870912;
            outFinalValues[i] = isVolumeParam(pid) ? getFinalParamVolume(neutral, combo)
                                                   : getFinalParamLinear(neutral, combo);
        } else {
            q31_t combo = mul32x32Rshift32(preset, range);
            for (std::size_t c = 0; c < state.cableCount; ++c) {
                if (state.cables[c].destination == pid) {
                    const q31_t sv = sources[static_cast<std::size_t>(state.cables[c].source)];
                    const q31_t amt = modifiedExpCableAmount(pid, state.cables[c].amount);
                    combo = cableToExp(combo, sv, amt);
                }
            }
            if (isHybridParam(pid)) {
                outFinalValues[i] = getFinalParamHybrid(neutral, combo);
            } else if (isDecayOrReleaseParam(pid)) {
                outFinalValues[i] = mul32x32Rshift32(neutral, lookupReleaseRate(combo));
            } else if (isAttackParam(pid)) {
                outFinalValues[i] = getExp(neutral, -combo);
            } else {
                outFinalValues[i] = getExp(neutral, combo);
            }
        }
    }
}

} // namespace deluge::audio::official
