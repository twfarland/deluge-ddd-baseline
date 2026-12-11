// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include <algorithm>

namespace deluge::adapters::platform {

bool DelugeApplicationShell::isTrackSoloed(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return false;
    return tracks_[trackIndex].soloed;
}

void DelugeApplicationShell::applyTrackSoloCmd(const SetTrackSoloCmd& c) noexcept {
    if (auto* target = findTrackSlot(c.trackId)) {
        target->soloed = c.solo;
    }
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
