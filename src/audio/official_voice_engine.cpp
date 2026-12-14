// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_voice_engine.hpp"
#include "official_param_curves.hpp"
#include <algorithm>

namespace deluge::audio::official {
namespace {

constexpr double kTwoPow32 = 4294967296.0;
constexpr double kInvTwoPow32 = 1.0 / kTwoPow32;

inline q31_t fastSineQ31(std::uint32_t phase32) noexcept {
    const float p01 = static_cast<float>(phase32) * static_cast<float>(kInvTwoPow32);
    return static_cast<q31_t>(fastSin2Pif(p01) * 2147483520.0f);
}

inline q31_t sampleWaveQ31(Waveform w, std::uint32_t phase32, std::uint32_t inc32, float pw, bool analog) noexcept {
    const double p01 = static_cast<double>(phase32) * kInvTwoPow32;
    const double dt = static_cast<double>(inc32) * kInvTwoPow32;
    float s = 0.0f;
    if (w == Waveform::Sine) {
        s = fastSin2Pif(static_cast<float>(p01));
    } else if (w == Waveform::Saw) {
        s = static_cast<float>(2.0 * p01 - 1.0) - polyBlep(p01, dt);
        if (analog) s = fastTanhf(s * 1.15f);
    } else if (w == Waveform::Square) {
        const double wClamped = static_cast<double>(std::clamp(pw, 0.05f, 0.95f));
        s = (p01 < wClamped) ? 1.0f : -1.0f;
        s += polyBlep(p01, dt);
        double sh = p01 - wClamped;
        if (sh < 0.0) sh += 1.0;
        s -= polyBlep(sh, dt);
        if (analog) s = fastTanhf(s * 1.1f);
    } else {
        s = static_cast<float>((p01 < 0.5) ? (4.0 * p01 - 1.0) : (3.0 - 4.0 * p01));
    }
    return static_cast<q31_t>(std::clamp(s, -1.0f, 1.0f) * 2147483520.0f);
}

inline std::uint32_t semiAndRatioToPhaseInc32(float semitone, float pitchRatio, float sampleRate) noexcept {
    const float hz = std::clamp(midiSemitoneToHz(semitone, sampleRate * 0.45f) * pitchRatio, 0.5f, sampleRate * 0.45f);
    return static_cast<std::uint32_t>(std::clamp(static_cast<double>(hz) * (kTwoPow32 / static_cast<double>(sampleRate)), 1.0, kTwoPow32 * 0.45));
}

inline q31_t nextVoiceNoiseQ31(std::uint32_t& rng) noexcept {
    if (rng == 0u) rng = 0x6D2B79F5u;
    std::uint32_t x = rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng = x;
    return static_cast<q31_t>(x);
}

inline q31_t sampleLfoQ31(Waveform w, std::uint32_t phase32) noexcept {
    const float p01 = static_cast<float>(phase32) * static_cast<float>(kInvTwoPow32);
    float s = 0.0f;
    if (w == Waveform::Sine) s = fastSin2Pif(p01);
    else if (w == Waveform::Saw) s = 2.0f * p01 - 1.0f;
    else if (w == Waveform::Square) s = (p01 < 0.5f) ? 1.0f : -1.0f;
    else s = (p01 < 0.5f) ? (4.0f * p01 - 1.0f) : (3.0f - 4.0f * p01);
    return static_cast<q31_t>(s * 2147483520.0f);
}

inline std::uint32_t syncedLfoPhaseInc(std::uint8_t syncLevel, std::uint16_t bpm, float sampleRate) noexcept {
    // Official Deluge syncLevel: 5 = 1/4, 6 = 1/8, 7 = 1/16, 4 = 1/2, 3 = 1 bar.
    const float hz = std::clamp((static_cast<float>(std::clamp<std::uint16_t>(bpm, 20u, 300u)) / 60.0f) *
                                fastExp2f(static_cast<float>(syncLevel) - 5.0f), 0.05f, 40.0f);
    return static_cast<std::uint32_t>(std::clamp(static_cast<double>(hz) * (kTwoPow32 / static_cast<double>(sampleRate)), 1.0, kTwoPow32 * 0.25));
}

} // namespace

inline float pitchFinalToRatio(q31_t finalPitch) noexcept {
    // Neutral pitch = 16777216 (2^24) => ratio 1.0f; exact zero-libm frequency multiplier.
    return std::clamp(static_cast<float>(finalPitch) * (1.0f / 16777216.0f), 0.03125f, 32.0f);
}

OfficialVoiceEngine::OfficialVoiceEngine(
    core::SampleRate sr, const OfficialVoiceConfig& cfg, std::size_t maxVoices, core::SampleFrame origin)
    : sampleRate_(sr), cfg_(cfg), cursor_(origin), voices_(maxVoices), backupVoices_(maxVoices) {
    cfg_.unisonNum = std::clamp<std::uint8_t>(cfg_.unisonNum, 1u, static_cast<std::uint8_t>(kMaxUnison));
    for (std::size_t c = 0; c < cfg_.patch.cableCount; ++c) {
        if (cfg_.patch.cables[c].destination == OfficialParamId::LpfFreq) lpfFreqHasCable_ = true;
    }
}

std::expected<OfficialVoiceEngine, EngineError> OfficialVoiceEngine::create(
    core::SampleRate sampleRate, const OfficialVoiceConfig& config,
    std::size_t maxVoices, core::SampleFrame origin) {
    if (sampleRate.value() == 0u) return std::unexpected(EngineError::InvalidSampleRate);
    if (maxVoices == 0u) return std::unexpected(EngineError::InvalidCapacity);
    return OfficialVoiceEngine(sampleRate, config, maxVoices, origin);
}

void OfficialVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    lfo1Phase_ = 0u;
    hasLastSemi_ = false;
    for (auto& v : voices_) v = VoiceSlot{};
}

void OfficialVoiceEngine::setLiveParamRaw(OfficialParamId param, q31_t rawValue) noexcept {
    cfg_.patch.presetValues[static_cast<std::size_t>(param)] = rawValue;
    if (param == OfficialParamId::HpfFreq && rawValue > -2147480000) cfg_.hpfEnabled = true;
}

void OfficialVoiceEngine::setLiveFilter01(float lpfCut01, float lpfRes01, float hpfCut01, float hpfRes01) noexcept {
    const auto toQ31 = [](float u) noexcept -> q31_t {
        const double d = static_cast<double>(std::clamp(u, 0.0f, 1.0f)) * 4294967295.0 - 2147483648.0;
        return static_cast<q31_t>(std::clamp(d, -2147483648.0, 2147483647.0));
    };
    setLiveParamRaw(OfficialParamId::LpfFreq, toQ31(lpfCut01));
    setLiveParamRaw(OfficialParamId::LpfResonance, toQ31(lpfRes01));
    setLiveParamRaw(OfficialParamId::HpfFreq, toQ31(hpfCut01));
    setLiveParamRaw(OfficialParamId::HpfResonance, toQ31(hpfRes01));
}

void OfficialVoiceEngine::setLiveSynthParams(
    std::uint8_t unisonNum, float ringModMix, float portamentoSeconds) noexcept {
    cfg_.unisonNum = std::clamp<std::uint8_t>(unisonNum, 1u, static_cast<std::uint8_t>(kMaxUnison));
    if (cfg_.synthMode != OfficialSynthMode::Fm) {
        cfg_.synthMode = (ringModMix > 0.25f) ? OfficialSynthMode::RingMod : OfficialSynthMode::Subtractive;
    }
    cfg_.portamentoSeconds = std::clamp(portamentoSeconds, 0.0f, 4.0f);
}

std::size_t OfficialVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0u;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

std::expected<void, EngineError> OfficialVoiceEngine::applyEvent(const core::SampleEvent& ev) noexcept {
    if (ev.kind == core::EventKind::On) {
        if (cfg_.polyMode == OfficialPolyMode::Legato || cfg_.polyMode == OfficialPolyMode::Mono) {
            for (auto& v : voices_) {
                if (v.active && v.identity != ev.identity) {
                    v.identity = ev.identity;
                    v.pitch = ev.pitch;
                    v.velocity = static_cast<std::uint8_t>(ev.velocity.value());
                    lastSemi_ = static_cast<double>(ev.pitch.value());
                    hasLastSemi_ = true;
                    const bool sameFrameLegato = (cfg_.polyMode == OfficialPolyMode::Legato && v.lastOffFrame == ev.frame.value());
                    if (sameFrameLegato) {
                        v.env1.stage = v.preOffStage1;
                        v.env1.pos = v.preOffPos1;
                        v.env2.stage = v.preOffStage2;
                        v.env2.pos = v.preOffPos2;
                    } else if (cfg_.polyMode == OfficialPolyMode::Mono ||
                               v.env1.stage == OfficialEnvStage::Release || v.env1.stage == OfficialEnvStage::Off) {
                        v.env1.noteOn();
                        v.env2.noteOn();
                    }
                    return {};
                }
            }
        }
        auto slotIdx = selectVoiceSlot(
            std::span<const VoiceSlot>{voices_}, ev.identity, allocPolicy_,
            [](const VoiceSlot& s) noexcept { return s.env1.stage == OfficialEnvStage::Release; });
        if (!slotIdx) return std::unexpected(slotIdx.error());
        auto& v = voices_[*slotIdx];
        v = VoiceSlot{};
        v.active = true;
        v.identity = ev.identity;
        v.pitch = ev.pitch;
        v.velocity = static_cast<std::uint8_t>(ev.velocity.value());
        const double target = static_cast<double>(ev.pitch.value());
        v.glideSemi = (cfg_.portamentoSeconds > 0.0005f && hasLastSemi_) ? lastSemi_ : target;
        lastSemi_ = target;
        hasLastSemi_ = true;
        for (std::size_t u = 0; u < cfg_.unisonNum; ++u) {
            v.parts[u].osc1Phase = static_cast<std::uint32_t>(u * 0x20000000u);
            v.parts[u].osc2Phase = static_cast<std::uint32_t>(u * 0x18000000u);
        }
        v.env1.noteOn();
        v.env2.noteOn();
        return {};
    }
    for (auto& v : voices_) {
        if (v.active && v.identity == ev.identity) {
            v.lastOffFrame = ev.frame.value();
            v.preOffStage1 = v.env1.stage;
            v.preOffPos1 = v.env1.pos;
            v.preOffStage2 = v.env2.stage;
            v.preOffPos2 = v.env2.pos;
            v.env1.noteOff();
            v.env2.noteOff();
            return {};
        }
    }
    if (allocPolicy_ == VoiceAllocationPolicy::StealOldest) return {};
    return std::unexpected(EngineError::MissingVoiceIdentity);
}

q31_t OfficialVoiceEngine::renderFmUnisonSample(
    UnisonPart& u, const std::array<q31_t, kOfficialParamCount>& fv,
    std::uint32_t inc1, std::uint32_t inc2, std::uint32_t m1Inc, std::uint32_t m2Inc) noexcept {
    const q31_t m1Amp = fv[static_cast<std::size_t>(OfficialParamId::Mod1Volume)];
    const q31_t m2Amp = fv[static_cast<std::size_t>(OfficialParamId::Mod2Volume)];
    // Official voice.cpp:1820 passes paramFinalValues[LOCAL_*_FEEDBACK] directly (no << 4!).
    const q31_t m1FbAmt = fv[static_cast<std::size_t>(OfficialParamId::Mod1Feedback)];
    const q31_t m2FbAmt = fv[static_cast<std::size_t>(OfficialParamId::Mod2Feedback)];
    const q31_t c1FbAmt = fv[static_cast<std::size_t>(OfficialParamId::Carrier1Feedback)];
    const q31_t c2FbAmt = fv[static_cast<std::size_t>(OfficialParamId::Carrier2Feedback)];
    const q31_t c1Amp = fv[static_cast<std::size_t>(OfficialParamId::OscAVolume)];
    const q31_t c2Amp = fv[static_cast<std::size_t>(OfficialParamId::OscBVolume)];

    q31_t m2Out = 0;
    if (m2Amp > 0) {
        const q31_t fb2 = signedSaturate<22>(mul32x32Rshift32(u.mod2Fb, m2FbAmt));
        u.mod2Phase += m2Inc;
        u.mod2Fb = fastSineQ31(u.mod2Phase + (static_cast<std::uint32_t>(fb2) << 8));
        m2Out = mul32x32Rshift32(u.mod2Fb, m2Amp);
    }
    q31_t modSum = 0;
    if (m1Amp > 0) {
        const q31_t fb1 = signedSaturate<22>(mul32x32Rshift32(u.mod1Fb, m1FbAmt));
        const std::uint32_t modIn = static_cast<std::uint32_t>(fb1) + (cfg_.mod2ToMod1 ? static_cast<std::uint32_t>(m2Out) : 0u);
        u.mod1Phase += m1Inc;
        u.mod1Fb = fastSineQ31(u.mod1Phase + (modIn << 8));
        modSum = mul32x32Rshift32(u.mod1Fb, m1Amp);
    }
    if (!cfg_.mod2ToMod1) modSum = addSaturate(modSum, m2Out);

    q31_t out = 0;
    if (c1Amp > 0) {
        const q31_t fbC1 = signedSaturate<22>(mul32x32Rshift32(u.carrier1Fb, c1FbAmt));
        u.osc1Phase += inc1;
        u.carrier1Fb = fastSineQ31(u.osc1Phase + ((static_cast<std::uint32_t>(modSum) + static_cast<std::uint32_t>(fbC1)) << 8));
        out = addSaturate(out, mul32x32Rshift32(u.carrier1Fb, c1Amp));
    }
    if (c2Amp > 0) {
        const q31_t fbC2 = signedSaturate<22>(mul32x32Rshift32(u.carrier2Fb, c2FbAmt));
        u.osc2Phase += inc2;
        u.carrier2Fb = fastSineQ31(u.osc2Phase + ((static_cast<std::uint32_t>(modSum) + static_cast<std::uint32_t>(fbC2)) << 8));
        out = addSaturate(out, mul32x32Rshift32(u.carrier2Fb, c2Amp));
    }
    return lshiftAndSaturate<1>(out);
}

q31_t OfficialVoiceEngine::renderSubUnisonSample(
    UnisonPart& u, const std::array<q31_t, kOfficialParamCount>& fv,
    std::uint32_t inc1, std::uint32_t inc2) noexcept {
    const q31_t c1Amp = fv[static_cast<std::size_t>(OfficialParamId::OscAVolume)];
    const q31_t c2Amp = fv[static_cast<std::size_t>(OfficialParamId::OscBVolume)];
    const q31_t noiseAmp = fv[static_cast<std::size_t>(OfficialParamId::NoiseVolume)];
    const float pw1 = 0.5f + static_cast<float>(fv[static_cast<std::size_t>(OfficialParamId::OscAPhaseWidth)]) * (0.44f / 2147483648.0f);
    const float pw2 = 0.5f + static_cast<float>(fv[static_cast<std::size_t>(OfficialParamId::OscBPhaseWidth)]) * (0.44f / 2147483648.0f);

    const std::uint32_t prev1 = u.osc1Phase;
    u.osc1Phase += inc1;
    if (cfg_.osc2Sync && u.osc1Phase < prev1) u.osc2Phase = 0u;
    else u.osc2Phase += inc2;

    const q31_t o1 = (c1Amp > 0) ? sampleWaveQ31(cfg_.osc1Wave, u.osc1Phase, inc1, pw1, cfg_.osc1Analog) : 0;
    const q31_t o2 = (c2Amp > 0) ? sampleWaveQ31(cfg_.osc2Wave, u.osc2Phase, inc2, pw2, cfg_.osc2Analog) : 0;
    q31_t sum = 0;
    if (cfg_.synthMode == OfficialSynthMode::RingMod) {
        sum = mul32x32Rshift32(o1, o2) << 1;
        sum = mul32x32Rshift32(sum, std::max(c1Amp, c2Amp));
    } else {
        sum = addSaturate(mul32x32Rshift32(o1, c1Amp), mul32x32Rshift32(o2, c2Amp));
    }
    if (noiseAmp > 0) sum = addSaturate(sum, mul32x32Rshift32(nextVoiceNoiseQ31(rngState_), noiseAmp));
    return lshiftAndSaturate<1>(sum);
}

OfficialVoiceEngine::UnisonIncs OfficialVoiceEngine::computeUnisonIncrements(
    double glideSemi, const std::array<q31_t, kOfficialParamCount>& fv) const noexcept {
    const float sr = static_cast<float>(sampleRate_.value());
    const float pitchRatio = pitchFinalToRatio(fv[static_cast<std::size_t>(OfficialParamId::Pitch)]);
    const float oscARatio = pitchRatio * pitchFinalToRatio(fv[static_cast<std::size_t>(OfficialParamId::OscAPitch)]);
    const float oscBRatio = pitchRatio * pitchFinalToRatio(fv[static_cast<std::size_t>(OfficialParamId::OscBPitch)]);
    const float mod1Ratio = pitchRatio * pitchFinalToRatio(fv[static_cast<std::size_t>(OfficialParamId::Mod1Pitch)]);
    const float mod2Ratio = pitchRatio * pitchFinalToRatio(fv[static_cast<std::size_t>(OfficialParamId::Mod2Pitch)]);
    const float baseSemi = static_cast<float>(glideSemi) + static_cast<float>(cfg_.soundTranspose);
    const float s1Base = baseSemi + static_cast<float>(cfg_.osc1Transpose) + static_cast<float>(cfg_.osc1Cents) * 0.01f;
    const float s2Base = baseSemi + static_cast<float>(cfg_.osc2Transpose) + static_cast<float>(cfg_.osc2Cents) * 0.01f;
    const float m1Semi = baseSemi + static_cast<float>(cfg_.mod1Transpose) + static_cast<float>(cfg_.mod1Cents) * 0.01f;
    const float m2Semi = baseSemi + static_cast<float>(cfg_.mod2Transpose) + static_cast<float>(cfg_.mod2Cents) * 0.01f;

    UnisonIncs incs{};
    const float detSpan = static_cast<float>(cfg_.unisonDetune) * 0.01f;
    for (std::uint8_t u = 0; u < cfg_.unisonNum; ++u) {
        const float off = (cfg_.unisonNum <= 1u)
            ? 0.0f
            : (2.0f * static_cast<float>(u) / static_cast<float>(cfg_.unisonNum - 1u) - 1.0f) * detSpan;
        incs.osc1[u] = semiAndRatioToPhaseInc32(s1Base + off, oscARatio, sr);
        incs.osc2[u] = semiAndRatioToPhaseInc32(s2Base + off, oscBRatio, sr);
        incs.mod1[u] = semiAndRatioToPhaseInc32(m1Semi + off, mod1Ratio, sr);
        incs.mod2[u] = semiAndRatioToPhaseInc32(m2Semi + off, mod2Ratio, sr);
    }
    return incs;
}

bool OfficialVoiceEngine::evaluateVoiceBlockParams(
    VoiceSlot& v, std::size_t count, q31_t lfo1Val,
    std::array<q31_t, kOfficialParamCount>& fv) noexcept {
    std::array<q31_t, kOfficialSourceCount> srcs{};
    srcs[static_cast<std::size_t>(OfficialPatchSource::Env1)] =
        static_cast<q31_t>((static_cast<std::int64_t>(v.env1.lastValue) - 1073741824LL) << 1);
    srcs[static_cast<std::size_t>(OfficialPatchSource::Env2)] =
        static_cast<q31_t>((static_cast<std::int64_t>(v.env2.lastValue) - 1073741824LL) << 1);
    srcs[static_cast<std::size_t>(OfficialPatchSource::Lfo1)] = lfo1Val;
    srcs[static_cast<std::size_t>(OfficialPatchSource::Lfo2)] = sampleLfoQ31(cfg_.lfo2Wave, v.lfo2Phase);
    srcs[static_cast<std::size_t>(OfficialPatchSource::Velocity)] =
        static_cast<q31_t>(std::clamp<std::int64_t>((static_cast<std::int64_t>(v.velocity) - 64) * 33554432LL, -2147483648LL, 2147483647LL));
    srcs[static_cast<std::size_t>(OfficialPatchSource::Note)] =
        static_cast<q31_t>(std::clamp<std::int64_t>((static_cast<std::int64_t>(v.pitch.value()) - 64) * 33554432LL, -2147483648LL, 2147483647LL));
    evaluateOfficialPatcher(cfg_.patch, srcs, fv);

    const std::uint32_t c32 = static_cast<std::uint32_t>(count);
    srcs[static_cast<std::size_t>(OfficialPatchSource::Env1)] = v.env1.render(
        c32, static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env1Attack)])),
        static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env1Decay)])),
        fv[static_cast<std::size_t>(OfficialParamId::Env1Sustain)],
        static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env1Release)])));
    srcs[static_cast<std::size_t>(OfficialPatchSource::Env2)] = v.env2.render(
        c32, static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env2Attack)])),
        static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env2Decay)])),
        fv[static_cast<std::size_t>(OfficialParamId::Env2Sustain)],
        static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Env2Release)])));
    if (v.env1.stage == OfficialEnvStage::Off) { v.active = false; return false; }

    evaluateOfficialPatcher(cfg_.patch, srcs, fv);
    const std::uint32_t lfo2Inc = (cfg_.lfo2SyncLevel >= 1u && cfg_.lfo2SyncLevel <= 12u)
        ? syncedLfoPhaseInc(cfg_.lfo2SyncLevel, cfg_.bpm, static_cast<float>(sampleRate_.value()))
        : static_cast<std::uint32_t>(std::max<q31_t>(1, fv[static_cast<std::size_t>(OfficialParamId::Lfo2Rate)]));
    v.lfo2Phase += lfo2Inc * c32;
    return true;
}

void OfficialVoiceEngine::renderVoiceSubBlock(
    VoiceSlot& v, std::size_t offset, std::size_t count,
    q31_t lfo1Val, StereoBufferView stereoOut) noexcept {
    std::array<q31_t, kOfficialParamCount> fv{};
    if (!evaluateVoiceBlockParams(v, count, lfo1Val, fv)) return;

    const float sr = static_cast<float>(sampleRate_.value());
    if (cfg_.portamentoSeconds > 0.0005f) {
        const float alpha = 1.0f - fastExp2f((-5.77078f * static_cast<float>(count)) / (cfg_.portamentoSeconds * sr));
        v.glideSemi += (static_cast<double>(v.pitch.value()) - v.glideSemi) * static_cast<double>(alpha);
    } else {
        v.glideSemi = static_cast<double>(v.pitch.value());
    }

    // Official sound.cpp:2530 doLPF bypass when LPF is wide open (0x7FFFFFD2+) with no cable and non-Drive mode.
    const bool doLpf = (cfg_.lpfMode != OfficialLpfMode::Off) &&
                       (cfg_.lpfMode == OfficialLpfMode::Transistor24dBDrive || lpfFreqHasCable_ ||
                        cfg_.patch.presetValues[static_cast<std::size_t>(OfficialParamId::LpfFreq)] < 2147483602);
    float filterGain = 1.0f;
    if (doLpf) {
        filterGain *= v.lpf.setConfig(fv[static_cast<std::size_t>(OfficialParamId::LpfFreq)],
                                      fv[static_cast<std::size_t>(OfficialParamId::LpfResonance)], cfg_.lpfMode);
    }
    if (cfg_.hpfEnabled) {
        filterGain *= v.hpf.setConfig(fv[static_cast<std::size_t>(OfficialParamId::HpfFreq)],
                                      fv[static_cast<std::size_t>(OfficialParamId::HpfResonance)]);
    }

    const UnisonIncs incs = computeUnisonIncrements(v.glideSemi, fv);
    const float env1F = static_cast<float>(v.env1.lastValue) * (1.0f / 2147483648.0f);
    const float localVolF = std::clamp(static_cast<float>(fv[static_cast<std::size_t>(OfficialParamId::Volume)]) * (1.0f / 134217728.0f), 0.0f, 4.0f);
    const float postFxVolF = std::clamp(static_cast<float>(fv[static_cast<std::size_t>(OfficialParamId::GlobalVolumePostFx)]) * (1.0f / 134217728.0f), 0.0f, 4.0f);
    const int uniShift = (cfg_.unisonNum > 4u) ? 3 : ((cfg_.unisonNum > 2u) ? 2 : ((cfg_.unisonNum > 1u) ? 1 : 0));
    // Official sound.cpp:3046 scales unison by 1/sqrt(N), compensating for acc >> uniShift so detuned
    // incoherent unison voices maintain exact 1/sqrt(N) RMS parity with single-oscillator patches.
    constexpr std::array<float, 9> kUnisonComp{
        1.0f, 1.0f, 1.4142136f, 2.3094011f, 2.0f, 3.5777088f, 3.2659863f, 3.0237158f, 2.8284271f};
    const float preClipGain = env1F * localVolF * kUnisonComp[cfg_.unisonNum] * filterGain * 0.40f;
    const float pan = std::clamp(static_cast<float>(fv[static_cast<std::size_t>(OfficialParamId::Pan)]) * (1.0f / 1073741824.0f), -1.0f, 1.0f);
    const float panL = equalPowerPanL(pan);
    const float panR = equalPowerPanR(pan);
    const float clipDrive = (cfg_.clippingAmount > 0u) ? fastExp2f(static_cast<float>(cfg_.clippingAmount) * 0.45f) : 0.0f;
    const float clipMakeup = (cfg_.clippingAmount > 0u) ? fastExp2f(-static_cast<float>(cfg_.clippingAmount) * 0.20f) : 1.0f;

    for (std::size_t i = 0; i < count; ++i) {
        q31_t acc = 0;
        for (std::uint8_t u = 0; u < cfg_.unisonNum; ++u) {
            const q31_t s = (cfg_.synthMode == OfficialSynthMode::Fm)
                ? renderFmUnisonSample(v.parts[u], fv, incs.osc1[u], incs.osc2[u], incs.mod1[u], incs.mod2[u])
                : renderSubUnisonSample(v.parts[u], fv, incs.osc1[u], incs.osc2[u]);
            acc = addSaturate(acc, s >> uniShift);
        }
        q31_t filt = doLpf ? v.lpf.processSample(acc, rngState_) : lshiftAndSaturate<1>(acc);
        if (cfg_.hpfEnabled) filt = v.hpf.processSample(filt);
        float out = (static_cast<float>(filt) * (1.0f / 2147483648.0f)) * preClipGain;
        if (clipDrive > 0.0f) out = fastTanhf(out * clipDrive) * clipMakeup;
        out *= postFxVolF;
        stereoOut.left[offset + i] += out * panL;
        stereoOut.right[offset + i] += out * panR;
    }
}

std::expected<RenderBlockResult, EngineError> OfficialVoiceEngine::renderStereoBlock(
    core::SampleFrame begin, core::SampleFrame end,
    std::span<const core::SampleEvent> events, StereoBufferView stereoOut) {
    auto validated = validateStereoRenderWindow(begin, end, cursor_, events, stereoOut.left.size(), stereoOut.right.size());
    if (!validated) return std::unexpected(validated.error());
    const std::size_t frameCount = *validated;
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const std::uint32_t savedLfo1 = lfo1Phase_;
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
        lfo1Phase_ = savedLfo1;
    };

    std::fill_n(stereoOut.left.data(), frameCount, 0.0f);
    std::fill_n(stereoOut.right.data(), frameCount, 0.0f);

    const std::uint32_t lfo1Inc = (cfg_.lfo1SyncLevel >= 1u && cfg_.lfo1SyncLevel <= 12u)
        ? syncedLfoPhaseInc(cfg_.lfo1SyncLevel, cfg_.bpm, static_cast<float>(sampleRate_.value()))
        : static_cast<std::uint32_t>(std::max<q31_t>(1, getExp(
              officialParamNeutral(OfficialParamId::Lfo1Rate),
              mul32x32Rshift32(cfg_.patch.presetValues[static_cast<std::size_t>(OfficialParamId::Lfo1Rate)],
                               officialParamRange(OfficialParamId::Lfo1Rate)))));

    std::size_t evIdx = 0u;
    std::size_t pos = 0u;
    while (pos < frameCount) {
        const std::uint64_t curFrame = begin.value() + pos;
        while (evIdx < events.size() && events[evIdx].frame.value() == curFrame) {
            if (auto res = applyEvent(events[evIdx++]); !res) {
                restore();
                return std::unexpected(res.error());
            }
        }
        std::size_t chunk = std::min<std::size_t>(32u, frameCount - pos);
        if (evIdx < events.size()) {
            const std::uint64_t nextEv = events[evIdx].frame.value();
            if (nextEv > curFrame) chunk = std::min<std::size_t>(chunk, static_cast<std::size_t>(nextEv - curFrame));
        }
        const q31_t lfo1Val = sampleLfoQ31(cfg_.lfo1Wave, lfo1Phase_);
        lfo1Phase_ += lfo1Inc * static_cast<std::uint32_t>(chunk);
        for (auto& v : voices_) {
            if (v.active) renderVoiceSubBlock(v, pos, chunk, lfo1Val, stereoOut);
        }
        pos += chunk;
    }
    for (std::size_t i = 0; i < frameCount; ++i) {
        stereoOut.left[i] = std::clamp(stereoOut.left[i], -1.0f, 1.0f);
        stereoOut.right[i] = std::clamp(stereoOut.right[i], -1.0f, 1.0f);
    }
    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

} // namespace deluge::audio::official
