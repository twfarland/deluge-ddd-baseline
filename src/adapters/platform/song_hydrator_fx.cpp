// SPDX-License-Identifier: GPL-3.0-or-later
#include "song_hydrator_fx.hpp"
#include "official_param_curves.hpp"
#include "platform_shell.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deluge::adapters::platform::detail {
namespace {

std::string lowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

} // namespace

void hydrateTrackFxAndSidechain(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    std::uint16_t bpm,
    HydratedTrackSlot& slot) {
    const float sr = static_cast<float>(sampleRate.value());
    if (patch.reverbAmount) {
        slot.reverbSend = std::clamp(audio::officialVolumeGain(*patch.reverbAmount) * 0.85f, 0.0f, 0.85f);
    } else if (slot.kind == HydratedEngineKind::SampleKit && !patch.drumPatches.empty()) {
        float sumRev = 0.0f;
        for (const auto& dp : patch.drumPatches) {
            if (dp.reverbAmount) sumRev += audio::officialVolumeGain(*dp.reverbAmount);
        }
        slot.reverbSend = std::clamp((sumRev / static_cast<float>(patch.drumPatches.size())) * 0.65f, 0.0f, 0.50f);
    }
    for (const auto& c : patch.patchCables) {
        if (lowerAscii(c.source) == "compressor" && lowerAscii(c.destination) == "volumepostreverbsend") {
            const float duck = std::clamp(std::abs(audio::officialCableDepth(c.amount)), 0.0f, 1.0f);
            slot.sidechainSend = std::max(slot.sidechainSend, duck);
        }
    }
    // Official Deluge GLOBAL_DELAY_FEEDBACK & MOD_FX_DEPTH are Linear params (not squared Volume).
    // Official track delay sums 100% dry + feedback-scaled echoes (preserveDry = true).
    const float delayFb = patch.delayFeedback ? audio::officialLinear01(*patch.delayFeedback) : 0.0f;
    if (delayFb > 0.01f) {
        const std::size_t dFrames = audio::officialDelayFrames(
            patch.delayRate, patch.delaySyncLevel, bpm, sr, 88200u);
        audio::DelayMode dm = audio::DelayMode::Digital;
        if (patch.delayPingPong && patch.delayAnalog) dm = audio::DelayMode::AnalogPingPong;
        else if (patch.delayPingPong) dm = audio::DelayMode::PingPong;
        else if (patch.delayAnalog) dm = audio::DelayMode::Analog;
        const audio::DelayParams dp{dm, dFrames, std::clamp(delayFb * 0.85f, 0.05f, 0.88f),
                                    std::clamp(delayFb, 0.05f, 0.88f), true};
        if (auto fx = audio::StereoDelayFx::create(dFrames + 64u, dp)) {
            slot.trackDelay.emplace(std::move(*fx));
            slot.delaySend = 0.0f;
        }
    }
    const std::string mfxLower = lowerAscii(patch.modFxType);
    const float mfxDepth = patch.modFxDepth ? audio::officialLinear01(*patch.modFxDepth) : 0.0f;
    if (mfxDepth > 0.01f && (mfxLower == "chorus" || mfxLower == "flanger" || mfxLower == "phaser")) {
        const auto mode = (mfxLower == "chorus") ? audio::ModFxMode::Chorus
                        : (mfxLower == "phaser") ? audio::ModFxMode::Phaser : audio::ModFxMode::Flanger;
        const float rateHz = std::clamp(
            patch.modFxRate ? audio::officialLfoHz(*patch.modFxRate) : 0.8f, 0.05f, 10.0f);
        const float fb = patch.modFxFeedback ? std::clamp(audio::officialLinear01(*patch.modFxFeedback) * 0.7f, 0.0f, 0.75f) : 0.25f;
        if (auto fx = audio::StereoModFx::create(sampleRate, {mode, rateHz, mfxDepth, fb, std::clamp(mfxDepth * 0.65f, 0.1f, 0.65f)})) {
            slot.trackModFx.emplace(std::move(*fx));
        }
    }
    const float bc = patch.bitcrushAmount ? audio::officialLinear01(*patch.bitcrushAmount) : 0.0f;
    const float srr = patch.sampleRateReduction ? audio::officialLinear01(*patch.sampleRateReduction) : 0.0f;
    const float bassG = patch.bass ? std::clamp(1.0f + audio::officialHybridSigned(*patch.bass) * 0.8f, 0.2f, 1.8f) : 1.0f;
    const float trebG = patch.treble ? std::clamp(1.0f + audio::officialHybridSigned(*patch.treble) * 0.8f, 0.2f, 1.8f) : 1.0f;
    const float sat = std::holds_alternative<audio::official::OfficialVoiceEngine>(slot.engine)
        ? 0.0f : std::clamp(static_cast<float>(patch.clippingAmount) / 15.0f, 0.0f, 0.9f);
    if (bc > 0.05f || srr > 0.05f || sat > 0.01f || std::abs(bassG - 1.0f) > 0.05f || std::abs(trebG - 1.0f) > 0.05f) {
        const auto bitDepth = static_cast<std::uint8_t>(std::clamp<int>(16 - static_cast<int>(bc * 12.0f), 4, 16));
        const auto dec = static_cast<std::uint8_t>(std::clamp<int>(1 + static_cast<int>(srr * srr * 16.0f), 1, 24));
        if (auto fx = audio::ToneAndGritFx::create(sampleRate, {bassG, trebG, sat, bitDepth, dec})) {
            slot.trackToneGrit.emplace(std::move(*fx));
        }
    }
}

void hydrateTrackAutomation(
    const persistence::ImportedPatchSummary& patch,
    HydratedTrackSlot& slot) {
    if (patch.automationLanes.empty()) return;
    std::vector<ImportedMotionNode> nodes;
    for (const auto& lane : patch.automationLanes) {
        const std::string p = lowerAscii(lane.paramName);
        std::optional<AutomationParam> target;
        bool useVolumeCurve = false;
        if (p == "lpffrequency") target = AutomationParam::LpfCutoff;
        else if (p == "lpfresonance") target = AutomationParam::LpfResonance;
        else if (p == "hpffrequency") target = AutomationParam::HpfCutoff;
        else if (p == "hpfresonance") target = AutomationParam::HpfResonance;
        else if (p == "volume") { target = AutomationParam::Gain; useVolumeCurve = true; }
        else if (p == "pan") target = AutomationParam::Pan;
        else if (p == "delayfeedback") { target = AutomationParam::DelaySend; useVolumeCurve = true; }
        else if (p == "reverbamount") { target = AutomationParam::ReverbSend; useVolumeCurve = true; }
        else if (p == "modulator1amount") { target = AutomationParam::FmMod1Index; useVolumeCurve = true; }
        else if (p == "modulator2amount") { target = AutomationParam::FmMod2Index; useVolumeCurve = true; }
        if (!target) continue;
        for (const auto& n : lane.nodes) {
            const float v01 = useVolumeCurve ? audio::officialVolumeGain(n.value) : audio::officialLinear01(n.value);
            nodes.push_back({n.tick, *target, v01, n.interpolated, n.value});
        }
    }
    if (!nodes.empty()) slot.automation.loadImportedNodes(std::move(nodes));
}

namespace {

audio::Waveform parseOfficialWave(std::string_view sv, audio::Waveform fallback) noexcept {
    const std::string l = lowerAscii(sv);
    if (l.find("square") != std::string::npos || l.find("pulse") != std::string::npos) return audio::Waveform::Square;
    if (l.find("tri") != std::string::npos) return audio::Waveform::Triangle;
    if (l.find("sine") != std::string::npos) return audio::Waveform::Sine;
    if (l.find("saw") != std::string::npos) return audio::Waveform::Saw;
    return fallback;
}

std::optional<audio::official::OfficialPatchSource> mapOfficialSource(std::string_view src) noexcept {
    using S = audio::official::OfficialPatchSource;
    const std::string l = lowerAscii(src);
    if (l == "envelope1" || l == "env1") return S::Env1;
    if (l == "envelope2" || l == "env2") return S::Env2;
    if (l == "lfo1") return S::Lfo1;
    if (l == "lfo2") return S::Lfo2;
    if (l == "velocity") return S::Velocity;
    if (l == "note") return S::Note;
    if (l == "aftertouch") return S::Aftertouch;
    if (l == "y") return S::YSlide;
    if (l == "compressor") return S::Compressor;
    return std::nullopt;
}

std::optional<audio::official::OfficialParamId> mapOfficialDest(std::string_view dst) noexcept {
    using P = audio::official::OfficialParamId;
    const std::string l = lowerAscii(dst);
    if (l == "volume") return P::Volume;
    if (l == "oscavolume") return P::OscAVolume;
    if (l == "oscbvolume") return P::OscBVolume;
    if (l == "noisevolume") return P::NoiseVolume;
    if (l == "modulator1volume") return P::Mod1Volume;
    if (l == "modulator2volume") return P::Mod2Volume;
    if (l == "volumepostreverbsend") return P::VolumePostReverbSend;
    if (l == "reverbamount") return P::ReverbAmount;
    if (l == "lpfresonance") return P::LpfResonance;
    if (l == "hpfresonance") return P::HpfResonance;
    if (l == "env1sustain") return P::Env1Sustain;
    if (l == "env2sustain") return P::Env2Sustain;
    if (l == "modulator1feedback") return P::Mod1Feedback;
    if (l == "modulator2feedback") return P::Mod2Feedback;
    if (l == "carrier1feedback") return P::Carrier1Feedback;
    if (l == "carrier2feedback") return P::Carrier2Feedback;
    if (l == "pan") return P::Pan;
    if (l == "oscaphasewidth") return P::OscAPhaseWidth;
    if (l == "oscbphasewidth") return P::OscBPhaseWidth;
    if (l == "lpffrequency") return P::LpfFreq;
    if (l == "hpffrequency") return P::HpfFreq;
    if (l == "pitch") return P::Pitch;
    if (l == "oscapitch") return P::OscAPitch;
    if (l == "oscbpitch") return P::OscBPitch;
    if (l == "modulator1pitch") return P::Mod1Pitch;
    if (l == "modulator2pitch") return P::Mod2Pitch;
    if (l == "env1attack") return P::Env1Attack;
    if (l == "env1decay") return P::Env1Decay;
    if (l == "env1release") return P::Env1Release;
    if (l == "env2attack") return P::Env2Attack;
    if (l == "env2decay") return P::Env2Decay;
    if (l == "env2release") return P::Env2Release;
    if (l == "lfo1rate") return P::Lfo1Rate;
    if (l == "lfo2rate") return P::Lfo2Rate;
    return std::nullopt;
}

void populateOfficialPatchValues(
    const persistence::ImportedPatchSummary& patch,
    audio::official::OfficialVoiceConfig& cfg) noexcept {
    using P = audio::official::OfficialParamId;
    auto setP = [&](P id, std::int32_t v) noexcept { cfg.patch.presetValues[static_cast<std::size_t>(id)] = v; };
    auto setOpt = [&](P id, std::optional<std::int32_t> opt) noexcept { if (opt) setP(id, *opt); };

    const bool hasXmlEnvs = (patch.attack != 0 || patch.decay != 0 || patch.sustain != 0 || patch.release != 0 ||
                             patch.volume.has_value() || patch.lpfFrequency.has_value());
    if (hasXmlEnvs) {
        setP(P::Env1Attack, patch.attack);
        setP(P::Env1Decay, patch.decay);
        setP(P::Env1Sustain, patch.sustain);
        setP(P::Env1Release, patch.release);
    } else {
        setP(P::Env1Attack, -2147483647 - 1);
        setP(P::Env1Decay, -429496730);
        setP(P::Env1Sustain, 2147483647);
        setP(P::Env1Release, -1073741824);
    }
    // Official sound.cpp:3812 maps XML <soundParams volume="..."> to GLOBAL_VOLUME_POST_FX (leaving LOCAL_VOLUME neutral 0 for cables).
    setOpt(P::GlobalVolumePostFx, patch.volume);
    setOpt(P::OscAVolume, patch.oscAVolume);
    setOpt(P::OscBVolume, patch.oscBVolume);
    setOpt(P::NoiseVolume, patch.noiseVolume);
    setOpt(P::Mod1Volume, patch.modulator1Amount);
    setOpt(P::Mod2Volume, patch.modulator2Amount);
    setOpt(P::Mod1Feedback, patch.modulator1Feedback);
    setOpt(P::Mod2Feedback, patch.modulator2Feedback);
    setOpt(P::Carrier1Feedback, patch.carrier1Feedback);
    setOpt(P::Carrier2Feedback, patch.carrier2Feedback);
    setOpt(P::Pan, patch.pan);
    setOpt(P::OscAPhaseWidth, patch.oscAPulseWidth);
    setOpt(P::OscBPhaseWidth, patch.oscBPulseWidth);
    setOpt(P::LpfFreq, patch.lpfFrequency);
    setOpt(P::LpfResonance, patch.lpfResonance);
    setOpt(P::HpfFreq, patch.hpfFrequency);
    setOpt(P::HpfResonance, patch.hpfResonance);
    setOpt(P::Env2Attack, patch.env2Attack);
    setOpt(P::Env2Decay, patch.env2Decay);
    setOpt(P::Env2Sustain, patch.env2Sustain);
    setOpt(P::Env2Release, patch.env2Release);
    setOpt(P::Lfo1Rate, patch.lfo1Rate);
    setOpt(P::Lfo2Rate, patch.lfo2Rate);

    for (const auto& c : patch.patchCables) {
        auto src = mapOfficialSource(c.source);
        auto dst = mapOfficialDest(c.destination);
        if (src && dst) {
            if (*src == audio::official::OfficialPatchSource::Compressor && *dst == P::VolumePostReverbSend) continue;
            cfg.patch.addCable(*src, *dst, c.amount);
            if (*dst == P::HpfFreq) cfg.hpfEnabled = true;
        }
    }
}

} // namespace

std::expected<audio::official::OfficialVoiceEngine, ShellError> buildOfficialVoiceEngine(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    core::SampleFrame origin,
    std::uint16_t bpm,
    bool isFm) {
    using namespace audio::official;
    OfficialVoiceConfig cfg{};
    const std::string modeLower = lowerAscii(patch.mode);
    if (isFm) cfg.synthMode = OfficialSynthMode::Fm;
    else if (modeLower.find("ring") != std::string::npos) cfg.synthMode = OfficialSynthMode::RingMod;
    else cfg.synthMode = OfficialSynthMode::Subtractive;

    const std::string polyLower = lowerAscii(patch.polyphonic);
    if (polyLower == "legato") cfg.polyMode = OfficialPolyMode::Legato;
    else if (polyLower == "mono") cfg.polyMode = OfficialPolyMode::Mono;
    else cfg.polyMode = OfficialPolyMode::Poly;

    const std::string lpfLower = lowerAscii(patch.lpfMode);
    if (lpfLower == "off") cfg.lpfMode = OfficialLpfMode::Off;
    else if (lpfLower.find("12") != std::string::npos) cfg.lpfMode = OfficialLpfMode::Transistor12dB;
    else if (lpfLower.find("drive") != std::string::npos) cfg.lpfMode = OfficialLpfMode::Transistor24dBDrive;
    else cfg.lpfMode = OfficialLpfMode::Transistor24dB;

    cfg.hpfEnabled = (patch.hpfFrequency && *patch.hpfFrequency > -2147480000);
    // Official 4.1.4 sound.cpp:3261: FM patches never run through LPF/HPF even if leftover XML filter tags exist.
    if (cfg.synthMode == OfficialSynthMode::Fm) {
        cfg.lpfMode = OfficialLpfMode::Off;
        cfg.hpfEnabled = false;
    }
    cfg.osc1Wave = parseOfficialWave(patch.osc1Type, audio::Waveform::Saw);
    cfg.osc2Wave = parseOfficialWave(patch.osc2Type, audio::Waveform::Square);
    cfg.osc1Analog = lowerAscii(patch.osc1Type).find("analog") != std::string::npos;
    cfg.osc2Analog = lowerAscii(patch.osc2Type).find("analog") != std::string::npos;
    cfg.osc2Sync = patch.osc2Sync;
    cfg.lfo1Wave = parseOfficialWave(patch.lfo1Type, audio::Waveform::Sine);
    cfg.lfo2Wave = parseOfficialWave(patch.lfo2Type, audio::Waveform::Triangle);
    cfg.soundTranspose = patch.soundTranspose;
    cfg.osc1Transpose = patch.osc1Transpose;
    cfg.osc1Cents = patch.osc1Cents;
    cfg.osc2Transpose = patch.osc2Transpose;
    cfg.osc2Cents = patch.osc2Cents;
    cfg.mod1Transpose = patch.mod1Transpose;
    cfg.mod1Cents = patch.mod1Cents;
    cfg.mod2Transpose = patch.mod2Transpose;
    cfg.mod2Cents = patch.mod2Cents;
    cfg.mod2ToMod1 = patch.mod2ToMod1;
    cfg.unisonNum = std::clamp<std::uint8_t>(patch.unison.num, 1u, 8u);
    cfg.unisonDetune = patch.unison.detune;
    cfg.unisonStereoSpread = patch.unison.stereoSpread;
    cfg.clippingAmount = patch.clippingAmount;
    cfg.lfo1SyncLevel = patch.lfo1SyncLevel;
    cfg.lfo2SyncLevel = patch.lfo2SyncLevel;
    cfg.bpm = bpm;
    if (patch.portamento) cfg.portamentoSeconds = audio::officialVolumeGain(*patch.portamento) * 1.2f;

    populateOfficialPatchValues(patch, cfg);
    auto eng = OfficialVoiceEngine::create(sampleRate, cfg, 16u, origin);
    if (!eng) return std::unexpected(ShellError::InitFailed);
    eng->setVoiceAllocationPolicy(audio::VoiceAllocationPolicy::StealOldest);
    return std::move(*eng);
}

} // namespace deluge::adapters::platform::detail
