// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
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

void DelugeApplicationShell::applyAutomationPlayback(core::AbsoluteTick tick) noexcept {
    for (auto& s : tracks_) {
        if (s.automation.count() == 0u) continue;
        const std::uint32_t loopLen = std::max<std::uint32_t>(1u, s.loopLengthTicks);
        const auto pos = static_cast<std::uint32_t>(tick.value() % loopLen);
        bool filterDirty = false;
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::LpfCutoff)) {
            s.liveCutoff = std::clamp(*v, 0.02f, 0.99f);
            filterDirty = true;
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::LpfResonance)) {
            s.liveResonance = std::clamp(*v, 0.0f, 0.92f);
            filterDirty = true;
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::HpfCutoff)) {
            s.liveHpfCutoff = std::clamp(*v, 0.0f, 0.98f);
            filterDirty = true;
        }
        if (filterDirty) {
            if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&s.engine)) {
                sub->setLiveDualFilter(s.liveCutoff, s.liveResonance, s.liveHpfCutoff, s.liveHpfResonance);
            }
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::DelaySend)) {
            s.delaySend = std::clamp(*v, 0.0f, 0.80f);
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::ReverbSend)) {
            s.reverbSend = std::clamp(*v, 0.0f, 0.80f);
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::SidechainSend)) {
            s.sidechainSend = std::clamp(*v, 0.0f, 1.0f);
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::Pan)) {
            s.pan = std::clamp(*v * 2.0f - 1.0f, -1.0f, 1.0f);
        }
        if (auto v = s.automation.sampleAtTick(pos, AutomationParam::Gain)) {
            s.gain = std::clamp(*v, 0.0f, 1.0f);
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
