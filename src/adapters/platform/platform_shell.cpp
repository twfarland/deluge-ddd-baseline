// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include <algorithm>
#include <numeric>

namespace deluge::adapters::platform {
namespace {

std::uint64_t framesToTickFloor(
    std::uint64_t frames, std::uint64_t num, std::uint64_t den) noexcept {
    // Portable exact floor(frames * num / den) without overflow for normal song lengths.
    const std::uint64_t q = frames / den;
    const std::uint64_t r = frames % den;
    return q * num + (r * num) / den;
}

} // namespace

DelugeApplicationShell::DelugeApplicationShell(
    core::Project project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    SdPathPolicy sdPolicy,
    core::SampleClock clock,
    core::RtProjectScheduler scheduler,
    audio::SubtractiveVoiceEngine subtractive,
    audio::OriginalFmVoiceEngine fm,
    audio::StereoMasterMixer mixer)
    : project_(std::move(project)),
      trackPatches_(std::move(trackPatches)),
      sdPolicy_(std::move(sdPolicy)),
      clock_(clock),
      scheduler_(std::move(scheduler)),
      subtractive_(std::move(subtractive)),
      fm_(std::move(fm)),
      mixer_(std::move(mixer)) {
    const std::uint64_t rawNum =
        static_cast<std::uint64_t>(clock_.bpm.value()) * static_cast<std::uint64_t>(clock_.ticksPerQuarter.value());
    const std::uint64_t rawDen = 60ULL * static_cast<std::uint64_t>(clock_.rate.value());
    const std::uint64_t g = std::gcd(rawNum, rawDen);
    ticksPerMinuteNum_ = rawNum / g;
    samplesPerMinuteDen_ = rawDen / g;

    const core::TimedEvent dummyTick{
        *core::AbsoluteTick::create(0), core::EventKind::Off,
        {*core::ActivationId::create(1), *core::NoteId::create(1), *core::AbsoluteTick::create(0)},
        *core::Pitch::create(60), *core::Velocity::create(1)};
    const core::TrackTimedEvent dummyTrack{
        *core::TrackId::create(1), *core::ClipId::create(1), std::nullopt, dummyTick};
    const core::SampleEvent dummySample{
        *core::SampleFrame::create(0), core::EventKind::Off,
        dummyTick.identity, dummyTick.pitch, dummyTick.velocity};

    schedBuf_.assign(64, dummyTrack);
    tr1Ticks_.assign(64, dummyTick);
    tr2Ticks_.assign(64, dummyTick);
    tr1Samples_.assign(64, dummySample);
    tr2Samples_.assign(64, dummySample);
}

std::expected<DelugeApplicationShell, ShellError> DelugeApplicationShell::create(
    core::Project project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    core::SampleRate sampleRate,
    core::BPM bpm,
    core::TicksPerQuarter tpqn,
    SdPathPolicy sdPolicy) {
    if (trackPatches.empty() && !project.tracks().empty()) {
        trackPatches.reserve(project.tracks().size());
        for (std::size_t i = 0; i < project.tracks().size(); ++i) {
            persistence::ImportedPatchSummary p{};
            p.name = "Track" + std::to_string(i + 1u);
            p.osc1Type = "saw";
            trackPatches.push_back(std::move(p));
        }
    }

    auto sched = core::RtProjectScheduler::create(project, 16, 64);
    if (!sched) return std::unexpected(ShellError::InitFailed);

    const auto originTick = *core::AbsoluteTick::create(0);
    const auto originFrame = *core::SampleFrame::create(0);
    if (!project.sections().empty()) {
        if (!sched->startFromStopped(originTick, project.sections().front().id())) {
            return std::unexpected(ShellError::InitFailed);
        }
    }

    audio::SubtractivePatchSpec subSpec{};
    subSpec.modRoutes[0] = {audio::ModSource::Env2, audio::ModDest::Cutoff, 0.35f};
    subSpec.modRoutes[1] = {audio::ModSource::Lfo1, audio::ModDest::Pan, 0.2f};
    subSpec.modRouteCount = 2;
    auto subPatch = audio::SubtractivePatch::create(subSpec);
    if (!subPatch) return std::unexpected(ShellError::InitFailed);
    auto subEng = audio::SubtractiveVoiceEngine::create(sampleRate, *subPatch, 8, originFrame);
    if (!subEng) return std::unexpected(ShellError::InitFailed);

    auto fmPatch = audio::OriginalFmPatch::create(audio::OriginalFmPatchSpec{});
    if (!fmPatch) return std::unexpected(ShellError::InitFailed);
    auto fmEng = audio::OriginalFmVoiceEngine::create(sampleRate, *fmPatch, 8, originFrame);
    if (!fmEng) return std::unexpected(ShellError::InitFailed);

    auto mixer = audio::StereoMasterMixer::create(sampleRate, kHardwareBlockFrames, 2048, 512);
    if (!mixer) return std::unexpected(ShellError::InitFailed);

    const core::SampleClock clock{sampleRate, bpm, tpqn, originTick, originFrame};
    return DelugeApplicationShell(
        std::move(project), std::move(trackPatches), std::move(sdPolicy),
        clock, std::move(*sched), std::move(*subEng), std::move(*fmEng), std::move(*mixer));
}

std::expected<void, ShellError> DelugeApplicationShell::enqueueIsrCommand(IsrCommand cmd) noexcept {
    if (!commandQueue_.push(cmd)) {
        return std::unexpected(ShellError::CommandQueueFull);
    }
    return {};
}

void DelugeApplicationShell::drainIsrCommands(
    std::size_t& tr1Count, std::size_t& tr2Count) noexcept {
    auto routeEvents = [&](std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            if (schedBuf_[i].track.value() == 1u) {
                if (tr1Count < tr1Ticks_.size()) tr1Ticks_[tr1Count++] = schedBuf_[i].event;
            } else {
                if (tr2Count < tr2Ticks_.size()) tr2Ticks_[tr2Count++] = schedBuf_[i].event;
            }
        }
    };

    IsrCommand cmd{};
    while (commandQueue_.pop(cmd)) {
        ++stats_.commandsApplied;
        switch (cmd.kind) {
            case IsrCommandKind::LaunchSection: {
                if (auto sid = core::SectionId::create(cmd.targetId)) {
                    const std::uint64_t targetTick = std::max(cmd.paramTick, tickCursor_.value());
                    if (auto t = core::AbsoluteTick::create(targetTick)) {
                        (void)scheduler_.requestSectionLaunch(*sid, *t);
                    }
                }
                break;
            }
            case IsrCommandKind::SetTrackMute: {
                if (auto tid = core::TrackId::create(cmd.targetId)) {
                    if (auto rel = scheduler_.setTrackMuteInto(*tid, cmd.flag, tickCursor_, schedBuf_)) {
                        routeEvents(*rel);
                    }
                }
                break;
            }
            case IsrCommandKind::SetStutter: {
                if (cmd.flag) {
                    const std::size_t loopLen = std::clamp<std::size_t>(
                        static_cast<std::size_t>(cmd.paramTick), 16u, 512u);
                    (void)mixer_.stutterFx().engage(loopLen);
                } else {
                    mixer_.stutterFx().disengage();
                }
                break;
            }
            case IsrCommandKind::StopTransport: {
                if (scheduler_.playing()) {
                    if (auto rel = scheduler_.stopInto(tickCursor_, schedBuf_)) {
                        routeEvents(*rel);
                    }
                }
                break;
            }
            case IsrCommandKind::StartTransport: {
                if (!scheduler_.playing()) {
                    std::optional<core::SectionId> sec;
                    if (auto sid = core::SectionId::create(cmd.targetId)) sec = *sid;
                    (void)scheduler_.startFromStopped(tickCursor_, sec);
                }
                break;
            }
        }
    }
}

std::expected<void, ShellError> DelugeApplicationShell::processAudioIsrBlock(
    audio::StereoBufferView out) noexcept {
    const std::size_t n = out.left.size();
    if (n == 0u || n > kHardwareBlockFrames || out.right.size() != n) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }

    std::size_t tr1Count = 0;
    std::size_t tr2Count = 0;
    drainIsrCommands(tr1Count, tr2Count);

    const core::SampleFrame beginFrame = sampleCursor_;
    auto endFrame = core::SampleFrame::create(beginFrame.value() + n);
    if (!endFrame) return std::unexpected(ShellError::AudioBlockFailure);

    const std::uint64_t endTickVal = framesToTickFloor(
        endFrame->value(), ticksPerMinuteNum_, samplesPerMinuteDen_);
    auto endTick = core::AbsoluteTick::create(std::max(endTickVal, tickCursor_.value()));
    if (!endTick) return std::unexpected(ShellError::AudioBlockFailure);

    if (scheduler_.playing() && endTick->value() > tickCursor_.value()) {
        std::array<int, 32> tickets{};
        for (int& t : tickets) {
            std::uint32_t x = rngState_;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            rngState_ = x;
            t = static_cast<int>(x % 20u); // 20 probability buckets (5% steps: 0..19)
        }
        auto stepRes = scheduler_.stepInto(
            tickCursor_, *endTick, tickets, schedBuf_, core::SchedulingLimits{64, 16, 64});
        if (!stepRes) return std::unexpected(ShellError::AudioBlockFailure);
        stats_.eventsScheduled += stepRes->eventCount;
        for (std::size_t i = 0; i < stepRes->eventCount; ++i) {
            if (schedBuf_[i].track.value() == 1u) {
                if (tr1Count < tr1Ticks_.size()) tr1Ticks_[tr1Count++] = schedBuf_[i].event;
            } else {
                if (tr2Count < tr2Ticks_.size()) tr2Ticks_[tr2Count++] = schedBuf_[i].event;
            }
        }
        tickCursor_ = *endTick;
    } else if (!scheduler_.playing()) {
        tickCursor_ = *endTick;
    }

    auto clampSampleEvents = [&](std::span<core::SampleEvent> evs) noexcept {
        for (auto& e : evs) {
            if (e.frame.value() < beginFrame.value()) e.frame = beginFrame;
            if (e.frame.value() >= endFrame->value()) {
                e.frame = *core::SampleFrame::create(endFrame->value() - 1u);
            }
        }
    };

    std::size_t tr1SampCount = 0;
    if (tr1Count > 0u) {
        auto mapped = core::rt::mapSampleEventsInto(
            clock_, std::span<const core::TimedEvent>{tr1Ticks_.data(), tr1Count}, tr1Samples_);
        if (!mapped) return std::unexpected(ShellError::AudioBlockFailure);
        tr1SampCount = *mapped;
        clampSampleEvents(std::span<core::SampleEvent>{tr1Samples_.data(), tr1SampCount});
    }

    std::size_t tr2SampCount = 0;
    if (tr2Count > 0u) {
        auto mapped = core::rt::mapSampleEventsInto(
            clock_, std::span<const core::TimedEvent>{tr2Ticks_.data(), tr2Count}, tr2Samples_);
        if (!mapped) return std::unexpected(ShellError::AudioBlockFailure);
        tr2SampCount = *mapped;
        clampSampleEvents(std::span<core::SampleEvent>{tr2Samples_.data(), tr2SampCount});
    }

    audio::StereoBufferView b1{std::span<float>{bus1L_.data(), n}, std::span<float>{bus1R_.data(), n}};
    audio::StereoBufferView b2{std::span<float>{bus2L_.data(), n}, std::span<float>{bus2R_.data(), n}};

    if (!subtractive_.renderStereoBlock(
            beginFrame, *endFrame,
            std::span<const core::SampleEvent>{tr1Samples_.data(), tr1SampCount}, b1)) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }
    if (!fm_.renderStereoBlock(
            beginFrame, *endFrame,
            std::span<const core::SampleEvent>{tr2Samples_.data(), tr2SampCount}, b2)) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }

    const std::array<audio::StereoBusInput, 2> buses{
        audio::StereoBusInput{b1.left, b1.right, 0.7f, -0.2f, 0.15f, 0.2f},
        audio::StereoBusInput{b2.left, b2.right, 0.6f, 0.2f, 0.1f, 0.2f}
    };
    if (!mixer_.mixAndProcess(buses, out)) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }

    sampleCursor_ = *endFrame;
    ++stats_.blocksProcessed;
    stats_.framesRendered += n;
    return {};
}

std::expected<std::string, ShellError> DelugeApplicationShell::saveSongSandboxed(
    std::string_view requestedPath,
    PlatformStorageBackend& storage) const {
    auto safePath = sdPolicy_.redirectSavePath(requestedPath);
    if (!safePath) return std::unexpected(ShellError::SdPolicyViolation);
    auto verifiedWrite = sdPolicy_.validateWrite(*safePath);
    if (!verifiedWrite) return std::unexpected(ShellError::SdPolicyViolation);

    auto xml = persistence::exportOfficialSongXml(project_, trackPatches_);
    if (!xml) return std::unexpected(ShellError::PersistenceFailure);
    if (!storage.writeTextFile(*verifiedWrite, *xml)) {
        return std::unexpected(ShellError::StorageFailure);
    }
    return *verifiedWrite;
}

std::expected<persistence::ImportedSong, ShellError> DelugeApplicationShell::loadSongReadOnly(
    std::string_view requestedPath,
    const PlatformStorageBackend& storage) const {
    auto safePath = sdPolicy_.validateRead(requestedPath);
    if (!safePath) return std::unexpected(ShellError::SdPolicyViolation);
    auto xml = storage.readTextFile(*safePath);
    if (!xml) return std::unexpected(ShellError::StorageFailure);
    auto imported = persistence::importOfficialSongXml(*xml);
    if (!imported) return std::unexpected(ShellError::PersistenceFailure);
    return std::move(*imported);
}

} // namespace deluge::adapters::platform
