// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include "official_param_curves.hpp"
#include <algorithm>

namespace deluge::adapters::platform {

bool DelugeApplicationShell::isTrackSoloed(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return false;
    return tracks_[trackIndex].soloed;
}

bool DelugeApplicationShell::isTrackAffectEntire(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return false;
    return tracks_[trackIndex].affectEntire;
}

std::size_t DelugeApplicationShell::trackAutomationCount(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return 0u;
    return tracks_[trackIndex].automation.count();
}

void DelugeApplicationShell::applyKitAffectEntireCmd(const SetKitAffectEntireCmd& c) noexcept {
    if (auto* target = findTrackSlot(c.trackId)) {
        target->affectEntire = c.affectEntire;
    }
}

void DelugeApplicationShell::applyRecordAutomationCmd(const RecordAutomationCmd& c) noexcept {
    if (auto* target = findTrackSlot(c.trackId)) {
        const std::uint32_t loopLen = std::max<std::uint32_t>(1u, target->loopLengthTicks);
        target->automation.recordPoint(c.tickModLoop % loopLen, c.param, c.value01);
    }
}

void DelugeApplicationShell::applySongMeta(const persistence::ImportedSongMeta& meta) noexcept {
    const float sr = static_cast<float>(clock_.rate.value());
    swing_.amount = meta.swingAmount;
    swing_.intervalTicks = meta.swingInterval;
    const float room = meta.reverbRoomSize ? std::clamp(audio::officialLinear01(*meta.reverbRoomSize), 0.05f, 0.96f) : 0.65f;
    const float damp = meta.reverbDampening ? std::clamp(audio::officialLinear01(*meta.reverbDampening), 0.0f, 1.0f) : 0.45f;
    const float width = meta.reverbWidth ? std::clamp(audio::officialLinear01(*meta.reverbWidth), 0.0f, 1.0f) : 1.0f;
    (void)mixer_.reverbFx().setParams({room, damp, 1.0f, width});

    const float mDelFb = meta.masterDelayFeedback ? audio::officialLinear01(*meta.masterDelayFeedback) : 0.0f;
    const std::size_t dFrames = audio::officialDelayFrames(
        meta.masterDelayRate, meta.delaySyncLevel, clock_.bpm.value(), sr, mixer_.delayFx().maxDelayFrames());
    audio::DelayMode dm = audio::DelayMode::Digital;
    if (meta.delayPingPong && meta.delayAnalog) dm = audio::DelayMode::AnalogPingPong;
    else if (meta.delayPingPong) dm = audio::DelayMode::PingPong;
    else if (meta.delayAnalog) dm = audio::DelayMode::Analog;
    (void)mixer_.delayFx().setParams({dm, dFrames, std::clamp(mDelFb * 0.85f, 0.0f, 0.88f), 1.0f});

    const float mfxDepth = meta.masterModFxDepth ? audio::officialLinear01(*meta.masterModFxDepth) : 0.0f;
    if (mfxDepth > 0.02f && !meta.modFxType.empty() && meta.modFxType != "none") {
        const auto mode = (meta.modFxType == "chorus") ? audio::ModFxMode::Chorus
                        : (meta.modFxType == "phaser") ? audio::ModFxMode::Phaser : audio::ModFxMode::Flanger;
        const float rateHz = std::clamp(
            meta.masterModFxRate ? audio::officialLfoHz(*meta.masterModFxRate) : 0.8f, 0.05f, 10.0f);
        (void)mixer_.modFx().setParams({mode, rateHz, mfxDepth, 0.25f, std::clamp(mfxDepth * 0.5f, 0.0f, 0.5f)});
    }
    const float bassG = meta.masterBass ? std::clamp(1.0f + audio::officialHybridSigned(*meta.masterBass) * 0.8f, 0.2f, 1.8f) : 1.0f;
    const float trebG = meta.masterTreble ? std::clamp(1.0f + audio::officialHybridSigned(*meta.masterTreble) * 0.8f, 0.2f, 1.8f) : 1.0f;
    const float bc = meta.masterBitcrushAmount ? audio::officialLinear01(*meta.masterBitcrushAmount) : 0.0f;
    const float srr = meta.masterSampleRateReduction ? audio::officialLinear01(*meta.masterSampleRateReduction) : 0.0f;
    const auto bitDepth = static_cast<std::uint8_t>(std::clamp<int>(16 - static_cast<int>(bc * 12.0f), 4, 16));
    const auto dec = static_cast<std::uint8_t>(std::clamp<int>(1 + static_cast<int>(srr * srr * 16.0f), 1, 24));
    (void)mixer_.toneFx().setParams({bassG, trebG, 0.0f, bitDepth, dec});
    if (meta.masterVolume) {
        // Official songParams.volume=0x3504F334 -> officialVolumeGain=0.50 -> *2.0 = 1.0x unity.
        mixer_.setMasterGain(std::clamp(audio::officialVolumeGain(*meta.masterVolume) * 2.0f, 0.0f, 2.0f));
    }
}

void DelugeApplicationShell::applyInitialPlayingClips(std::span<const core::ClipId> playingClips) noexcept {
    if (playingClips.empty()) return;
    if (scheduler_.playing()) (void)scheduler_.stopInto(tickCursor_, schedBuf_);
    (void)scheduler_.startClipsFromStopped(tickCursor_, playingClips);
    // Update each track's loopLengthTicks to match its active playing clip (for accurate motion loop length).
    const auto& tracks = editor_.project().tracks();
    for (std::size_t ti = 0; ti < tracks.size() && ti < tracks_.size(); ++ti) {
        for (const auto& cd : tracks[ti].clips()) {
            const auto cid = core::clipIdOf(cd);
            if (std::find(playingClips.begin(), playingClips.end(), cid) != playingClips.end()) {
                tracks_[ti].loopLengthTicks = std::max<std::uint32_t>(1u, core::clipLoopLengthOf(cd).value());
                tracks_[ti].muted = false;
                break;
            }
        }
    }
    syncEffectiveTrackMutes();
}

namespace {

void applyOfficialMotionAutomation(
    HydratedTrackSlot& s,
    audio::official::OfficialVoiceEngine& off,
    std::uint32_t pos,
    std::uint32_t loopLen) noexcept {
    using P = audio::official::OfficialParamId;
    const auto toQ31 = [](float u) noexcept -> audio::official::q31_t {
        const double d = static_cast<double>(std::clamp(u, 0.0f, 1.0f)) * 4294967295.0 - 2147483648.0;
        return static_cast<audio::official::q31_t>(std::clamp(d, -2147483648.0, 2147483647.0));
    };
    auto applyOne = [&](AutomationParam ap, P op) noexcept {
        if (auto r = s.automation.sampleRawAtTick(pos, ap, loopLen)) off.setLiveParamRaw(op, *r);
        else if (auto v = s.automation.sampleAtTick(pos, ap, loopLen)) off.setLiveParamRaw(op, toQ31(*v));
    };
    applyOne(AutomationParam::LpfCutoff, P::LpfFreq);
    applyOne(AutomationParam::LpfResonance, P::LpfResonance);
    applyOne(AutomationParam::HpfCutoff, P::HpfFreq);
    applyOne(AutomationParam::HpfResonance, P::HpfResonance);
    applyOne(AutomationParam::FmMod1Index, P::Mod1Volume);
    applyOne(AutomationParam::FmMod2Index, P::Mod2Volume);
    applyOne(AutomationParam::Gain, P::GlobalVolumePostFx);
    applyOne(AutomationParam::Pan, P::Pan);
}

} // namespace

void DelugeApplicationShell::applyAutomationPlayback(core::AbsoluteTick tick) noexcept {
    for (auto& s : tracks_) {
        if (s.automation.count() == 0u) continue;
        const std::uint32_t loopLen = std::max<std::uint32_t>(1u, s.loopLengthTicks);
        const auto pos = static_cast<std::uint32_t>(tick.value() % loopLen);
        bool filterDirty = false;
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::LpfCutoff, loopLen)) {
            s.liveCutoff = std::clamp(*v, 0.02f, 0.99f);
            filterDirty = true;
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::LpfResonance, loopLen)) {
            s.liveResonance = std::clamp(*v, 0.0f, 0.92f);
            filterDirty = true;
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::HpfCutoff, loopLen)) {
            s.liveHpfCutoff = std::clamp(*v, 0.0f, 0.98f);
            filterDirty = true;
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::HpfResonance, loopLen)) {
            s.liveHpfResonance = std::clamp(*v, 0.0f, 0.92f);
            filterDirty = true;
        }
        if (auto* off = std::get_if<audio::official::OfficialVoiceEngine>(&s.engine)) {
            applyOfficialMotionAutomation(s, *off, pos, loopLen);
        } else if (filterDirty) {
            if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&s.engine)) {
                sub->setLiveDualFilter(s.liveCutoff, s.liveResonance, s.liveHpfCutoff, s.liveHpfResonance);
            } else if (auto* fm = std::get_if<audio::OriginalFmVoiceEngine>(&s.engine)) {
                fm->setLiveFilter(s.liveCutoff, s.liveResonance);
            }
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::DelaySend, loopLen)) {
            if (s.trackDelay) {
                auto dp = s.trackDelay->params();
                const float fb = std::clamp(*v, 0.0f, 0.88f);
                dp.feedback = std::clamp(fb * 0.85f, 0.0f, 0.88f);
                dp.mix = fb;
                (void)s.trackDelay->setParams(dp);
            } else {
                s.delaySend = std::clamp(*v, 0.0f, 0.80f);
            }
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::ReverbSend, loopLen)) {
            s.reverbSend = std::clamp(*v, 0.0f, 0.80f);
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::SidechainSend, loopLen)) {
            s.sidechainSend = std::clamp(*v, 0.0f, 1.0f);
        }
        if (!std::holds_alternative<audio::official::OfficialVoiceEngine>(s.engine)) {
            if (auto v = s.automation.sampleAtTick(pos, AutomationParam::Pan, loopLen)) {
                s.pan = std::clamp(*v * 2.0f - 1.0f, -1.0f, 1.0f);
            }
            if (auto v = s.automation.sampleAtTick(pos, AutomationParam::Gain, loopLen)) {
                s.gain = std::clamp(*v, 0.0f, 1.0f);
            }
        }
    }
}

void DelugeApplicationShell::syncEffectiveTrackMutes() noexcept {
    bool anySolo = false;
    for (const auto& s : tracks_) {
        if (s.soloed) { anySolo = true; break; }
    }
    for (auto& s : tracks_) {
        const bool effectiveMute = anySolo ? !s.soloed : s.muted;
        if (effectiveMute) releaseTrackAuditions(s);
        if (auto rel = scheduler_.setTrackMuteInto(s.trackId, effectiveMute, tickCursor_, schedBuf_)) {
            for (std::size_t i = 0; i < *rel; ++i) routeEventToTrack(schedBuf_[i]);
        }
    }
}

void DelugeApplicationShell::applyTrackMuteCmd(const SetTrackMuteCmd& c) noexcept {
    if (auto* target = findTrackSlot(c.trackId)) {
        target->muted = c.muted;
    }
    syncEffectiveTrackMutes();
}

void DelugeApplicationShell::applyTrackSoloCmd(const SetTrackSoloCmd& c) noexcept {
    if (auto* target = findTrackSlot(c.trackId)) {
        target->soloed = c.solo;
    }
    syncEffectiveTrackMutes();
}

void DelugeApplicationShell::applyFxRackCmd(const SetFxRackCmd& c) noexcept {
    (void)mixer_.delayFx().setParams(audio::DelayParams{
        c.delayMode,
        std::clamp<std::size_t>(c.delayFrames, 1u, 88200u),
        std::clamp(c.delayFeedback, 0.0f, 0.92f),
        1.0f});
    (void)mixer_.reverbFx().setParams(audio::ReverbParams{
        std::clamp(c.reverbRoomSize, 0.0f, 0.95f),
        std::clamp(c.reverbDamping, 0.0f, 1.0f),
        1.0f});
    (void)mixer_.modFx().setParams(audio::ModFxParams{
        c.modFxMode,
        std::clamp(c.modFxRateHz, 0.05f, 10.0f),
        std::clamp(c.modFxDepth, 0.0f, 1.0f),
        0.25f,
        (c.modFxMode == audio::ModFxMode::Off) ? 0.0f : 0.45f});
}

bool DelugeApplicationShell::syncProjectToScheduler() {
    auto nextSched = core::RtProjectScheduler::create(editor_.project(), 16, 128);
    if (!nextSched) return false;
    const bool wasPlaying = scheduler_.playing();
    const auto activeSec = scheduler_.activeSection();
    if (wasPlaying) {
        if (activeSec) (void)nextSched->startFromStopped(tickCursor_, *activeSec);
        else if (!editor_.project().sections().empty()) {
            (void)nextSched->startFromStopped(tickCursor_, editor_.project().sections().front().id());
        }
    }
    scheduler_ = std::move(*nextSched);
    syncEffectiveTrackMutes();
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        tracks_[i].stepMask16 = editor_.stepMask16(i);
    }
    return true;
}

std::expected<bool, LiveEditError> DelugeApplicationShell::toggleClipStepLive(
    std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, std::uint8_t velocity) {
    auto res = editor_.toggleClipStep(trackIndex, stepCol16, midiPitch, velocity);
    if (!res) return std::unexpected(res.error());
    if (!syncProjectToScheduler()) return std::unexpected(LiveEditError::DomainRejected);
    return *res;
}

std::expected<void, LiveEditError> DelugeApplicationShell::editStepNoteParamsLive(
    std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, const StepParamEdit& edit) {
    auto res = editor_.editStepNoteParams(trackIndex, stepCol16, midiPitch, edit);
    if (!res) return std::unexpected(res.error());
    if (!syncProjectToScheduler()) return std::unexpected(LiveEditError::DomainRejected);
    return {};
}

std::expected<void, LiveEditError> DelugeApplicationShell::undoLiveEdit() {
    auto res = editor_.undo();
    if (!res) return std::unexpected(res.error());
    if (!syncProjectToScheduler()) return std::unexpected(LiveEditError::DomainRejected);
    return {};
}

std::expected<void, LiveEditError> DelugeApplicationShell::redoLiveEdit() {
    auto res = editor_.redo();
    if (!res) return std::unexpected(res.error());
    if (!syncProjectToScheduler()) return std::unexpected(LiveEditError::DomainRejected);
    return {};
}

std::expected<core::ClipId, LiveEditError> DelugeApplicationShell::cloneTrackClipLive(std::size_t trackIndex) {
    auto res = editor_.cloneFirstClip(trackIndex);
    if (!res) return std::unexpected(res.error());
    if (!syncProjectToScheduler()) return std::unexpected(LiveEditError::DomainRejected);
    return *res;
}

std::expected<std::string, ResampleError> DelugeApplicationShell::flushResampleWav(
    std::string_view fileName, PlatformStorageBackend& storage) const {
    return resampler_.flushToSandboxedWav(fileName, sdPolicy_, storage);
}

} // namespace deluge::adapters::platform
