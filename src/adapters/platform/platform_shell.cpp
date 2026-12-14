// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include "official_param_curves.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::adapters::platform {
namespace {

template <typename... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

} // namespace

DelugeApplicationShell::DelugeApplicationShell(
    core::Project project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    SdPathPolicy sdPolicy,
    core::SampleClock clock,
    core::RtProjectScheduler scheduler,
    media::ClusterSampleCache sampleCache,
    std::vector<HydratedTrackSlot> tracks,
    audio::StereoMasterMixer mixer,
    std::size_t wavSamplesLoaded,
    std::size_t synthFallbackSamples)
    : editor_(std::move(project)),
      resampler_(*StereoResampleRecorder::create(44100u, clock.rate.value())),
      trackPatches_(std::move(trackPatches)),
      sdPolicy_(std::move(sdPolicy)),
      clock_(clock),
      scheduler_(std::move(scheduler)),
      sampleCache_(std::move(sampleCache)),
      tracks_(std::move(tracks)),
      mixer_(std::move(mixer)),
      wavSamplesLoaded_(wavSamplesLoaded),
      synthFallbackSamples_(synthFallbackSamples),
      samplesPerMinuteDen_(60ULL * static_cast<std::uint64_t>(clock_.rate.value())) {
    const core::TimedEvent dummyTick{
        *core::AbsoluteTick::create(0), core::EventKind::Off,
        {*core::ActivationId::create(1), *core::NoteId::create(1), *core::AbsoluteTick::create(0)},
        *core::Pitch::create(60), *core::Velocity::create(1)};
    const core::TrackTimedEvent dummyTrack{
        *core::TrackId::create(1), *core::ClipId::create(1), std::nullopt, dummyTick};
    schedBuf_.assign(128, dummyTrack);
}

std::expected<DelugeApplicationShell, ShellError> DelugeApplicationShell::create(
    core::Project project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    core::SampleRate sampleRate,
    core::BPM bpm,
    core::TicksPerQuarter tpqn,
    SdPathPolicy sdPolicy,
    const PlatformStorageBackend* sampleStorage) {
    if (project.tracks().size() > kMaxHydratedTracks) return std::unexpected(ShellError::InitFailed);

    auto sched = core::RtProjectScheduler::create(project, 16, 128);
    if (!sched) return std::unexpected(ShellError::InitFailed);

    const auto originTick = *core::AbsoluteTick::create(0);
    const auto originFrame = *core::SampleFrame::create(0);
    if (!project.sections().empty() && !sched->startFromStopped(originTick, project.sections().front().id())) {
        return std::unexpected(ShellError::InitFailed);
    }

    auto cache = media::ClusterSampleCache::create(256, 32);
    if (!cache) return std::unexpected(ShellError::InitFailed);

    auto hydrated = hydrateProjectTracks(
        project, std::move(trackPatches), sampleRate, sdPolicy, sampleStorage, *cache, bpm.value());
    if (!hydrated) return std::unexpected(hydrated.error());

    auto mixer = audio::StereoMasterMixer::create(sampleRate, kHardwareBlockFrames, 88200, 512);
    if (!mixer) return std::unexpected(ShellError::InitFailed);

    const core::SampleClock clock{sampleRate, bpm, tpqn, originTick, originFrame};
    DelugeApplicationShell shell(
        std::move(project), std::move(hydrated->resolvedPatches), std::move(sdPolicy),
        clock, std::move(*sched), std::move(*cache), std::move(hydrated->tracks),
        std::move(*mixer), hydrated->wavSamplesLoaded, hydrated->synthFallbackSamples);
    shell.syncEffectiveTrackMutes();
    return shell;
}

std::expected<std::pair<DelugeApplicationShell, SongLoadSummary>, ShellError>
DelugeApplicationShell::createFromSongFile(
    std::string_view requestedSongPath,
    const PlatformStorageBackend& storage,
    core::SampleRate sampleRate,
    core::TicksPerQuarter tpqn,
    SdPathPolicy sdPolicy) {
    auto safePath = sdPolicy.validateRead(requestedSongPath);
    if (!safePath) return std::unexpected(ShellError::SdPolicyViolation);
    auto xml = storage.readTextFile(*safePath);
    if (!xml) return std::unexpected(ShellError::StorageFailure);
    auto imported = persistence::importOfficialSongXml(*xml);
    if (!imported) return std::unexpected(ShellError::PersistenceFailure);

    auto bpm = core::BPM::create(imported->bpm);
    if (!bpm) bpm = core::BPM::create(120);
    auto resolvedTpqn = core::TicksPerQuarter::create(imported->meta.ticksPerQuarter);
    const auto effectiveTpqn = resolvedTpqn ? *resolvedTpqn : tpqn;

    SongLoadSummary summary{};
    summary.firmwareVersion = imported->firmwareVersion;
    summary.bpm = bpm->value();
    summary.diagnostics = imported->diagnostics;

    auto shell = DelugeApplicationShell::create(
        std::move(imported->project), std::move(imported->trackPatches),
        sampleRate, *bpm, effectiveTpqn, std::move(sdPolicy), &storage);
    if (!shell) return std::unexpected(shell.error());
    shell->applySongMeta(imported->meta);
    if (!imported->initialPlayingClips.empty()) {
        shell->applyInitialPlayingClips(imported->initialPlayingClips);
    }

    summary.hydratedTracks = shell->hydratedTrackCount();
    summary.wavSamplesLoaded = shell->wavSamplesLoadedCount();
    summary.synthFallbackSamples = shell->synthFallbackSamplesCount();
    return std::make_pair(std::move(*shell), std::move(summary));
}

std::optional<HydratedEngineKind> DelugeApplicationShell::hydratedEngineKind(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? std::optional<HydratedEngineKind>(tracks_[trackIndex].kind) : std::nullopt;
}

std::optional<core::TrackId> DelugeApplicationShell::trackIdAt(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? std::optional<core::TrackId>(tracks_[trackIndex].trackId) : std::nullopt;
}

bool DelugeApplicationShell::isTrackMuted(std::size_t trackIndex) const noexcept {
    return trackIndex < tracks_.size() && tracks_[trackIndex].muted;
}

std::uint16_t DelugeApplicationShell::trackStepMask16(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].stepMask16 : 0u;
}

float DelugeApplicationShell::trackCutoffNormalized(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].liveCutoff : 0.72f;
}

float DelugeApplicationShell::trackResonanceNormalized(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].liveResonance : 0.18f;
}

float DelugeApplicationShell::trackHpfCutoffNormalized(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].liveHpfCutoff : 0.0f;
}

float DelugeApplicationShell::trackSidechainSend(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].sidechainSend : 0.0f;
}

core::ArpConfig DelugeApplicationShell::trackArpConfig(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].arpeggiator.config() : core::ArpConfig{};
}

std::size_t DelugeApplicationShell::activeAuditionCount(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return 0u;
    std::size_t count = 0u;
    for (const auto& entry : tracks_[trackIndex].activeAuditions) {
        if (entry.active) ++count;
    }
    return count;
}

std::expected<void, ShellError> DelugeApplicationShell::enqueueIsrCommand(IsrCommand cmd) noexcept {
    if (!commandQueue_.push(cmd)) return std::unexpected(ShellError::CommandQueueFull);
    return {};
}

void DelugeApplicationShell::routeEventToTrack(const core::TrackTimedEvent& tev) noexcept {
    for (auto& slot : tracks_) {
        if (slot.trackId == tev.track) {
            const auto midiNote = static_cast<std::uint8_t>(
                std::clamp<std::int32_t>(tev.event.pitch.value(), 0, 127));
            const auto midiVel = static_cast<std::uint8_t>(tev.event.velocity.value() & 0x7Fu);
            if (slot.midiChannel >= 1u && slot.midiChannel <= 16u) {
                (void)externalOutQueue_.push(ExternalOutputEvent{
                    tev.event.kind == core::EventKind::On ? ExternalOutputEvent::Kind::MidiNoteOn
                                                          : ExternalOutputEvent::Kind::MidiNoteOff,
                    slot.midiChannel, midiNote, midiVel});
            } else if (slot.cvChannel >= 1u && slot.cvChannel <= 2u) {
                (void)externalOutQueue_.push(ExternalOutputEvent{
                    tev.event.kind == core::EventKind::On ? ExternalOutputEvent::Kind::CvGateOn
                                                          : ExternalOutputEvent::Kind::CvGateOff,
                    slot.cvChannel, midiNote, midiVel});
            }
            if (slot.tickCount < slot.tickEvents.size()) slot.tickEvents[slot.tickCount++] = tev.event;
            return;
        }
    }
}

void DelugeApplicationShell::emitAuditionOff(HydratedTrackSlot& slot, ActiveAudition& entry) noexcept {
    if (!entry.active) return;
    auto pitch = core::Pitch::create(static_cast<std::int32_t>(entry.pitch));
    auto vel = core::Velocity::create(1u);
    if (pitch && vel && slot.tickCount < slot.tickEvents.size()) {
        slot.tickEvents[slot.tickCount++] = core::TimedEvent{
            tickCursor_, core::EventKind::Off, entry.identity, *pitch, *vel};
    }
    entry.active = false;
}

void DelugeApplicationShell::releaseTrackAuditions(HydratedTrackSlot& slot) noexcept {
    for (auto& entry : slot.activeAuditions) {
        if (entry.active) emitAuditionOff(slot, entry);
    }
    slot.arpeggiator.stopInto(tickCursor_, slot.tickEvents, slot.tickCount);
}

void DelugeApplicationShell::releaseAllAuditions() noexcept {
    for (auto& slot : tracks_) releaseTrackAuditions(slot);
}

void DelugeApplicationShell::applyAudition(
    std::uint32_t trackId, std::uint8_t pitchVal, std::uint8_t velVal, bool isNoteOn) noexcept {
    const std::uint8_t clampedPitch = static_cast<std::uint8_t>(pitchVal & 0x7Fu);
    HydratedTrackSlot* target = nullptr;
    for (auto& slot : tracks_) {
        if (slot.trackId.value() == trackId || trackId == 0u) {
            target = &slot;
            break;
        }
    }
    if (target == nullptr) return;

    if (target->arpeggiator.config().mode != core::ArpMode::Off) {
        if (isNoteOn) target->arpeggiator.noteOn(clampedPitch, velVal, tickCursor_);
        else target->arpeggiator.noteOff(clampedPitch, tickCursor_, target->tickEvents, target->tickCount);
        return;
    }

    if (!isNoteOn) {
        for (auto& entry : target->activeAuditions) {
            if (entry.active && entry.pitch == clampedPitch) {
                emitAuditionOff(*target, entry);
                return;
            }
        }
        return; // Stray Note-Off for an unheld pitch is a clean no-op.
    }

    ActiveAudition* freeEntry = nullptr;
    for (auto& entry : target->activeAuditions) {
        if (entry.active && entry.pitch == clampedPitch) emitAuditionOff(*target, entry);
        if (!entry.active && freeEntry == nullptr) freeEntry = &entry;
    }
    if (freeEntry == nullptr) {
        emitAuditionOff(*target, target->activeAuditions[0]);
        freeEntry = &target->activeAuditions[0];
    }

    const auto clampedVel = std::clamp<std::uint32_t>(velVal, 1u, 127u);
    auto pitch = core::Pitch::create(static_cast<std::int32_t>(clampedPitch));
    auto vel = core::Velocity::create(clampedVel);
    auto act = core::ActivationId::create(++nextAuditionActivation_);
    auto nid = core::NoteId::create(static_cast<std::uint32_t>(clampedPitch) + 1u);
    if (!pitch || !vel || !act || !nid || target->tickCount >= target->tickEvents.size()) return;

    const core::EventIdentity id{*act, *nid, tickCursor_};
    freeEntry->active = true;
    freeEntry->pitch = clampedPitch;
    freeEntry->identity = id;
    target->tickEvents[target->tickCount++] = core::TimedEvent{
        tickCursor_, core::EventKind::On, id, *pitch, *vel};
}

HydratedTrackSlot* DelugeApplicationShell::findTrackSlot(std::uint32_t trackId) noexcept {
    for (auto& slot : tracks_) {
        if (slot.trackId.value() == trackId) return &slot;
    }
    return nullptr;
}

void DelugeApplicationShell::applyTrackSynthParams(const SetTrackSynthParamsCmd& c) noexcept {
    auto* s = findTrackSlot(c.trackId);
    if (s == nullptr) return;
    if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&s->engine)) {
        auto spec = sub->patchSpec();
        spec.unisonNum = std::clamp<std::uint8_t>(c.unisonNum, 1u, 8u);
        spec.unisonDetuneCents = (spec.unisonNum > 1u && spec.unisonDetuneCents < 1.0f) ? 10.0f : spec.unisonDetuneCents;
        spec.ringModMix = std::clamp(c.ringModMix, 0.0f, 1.0f);
        spec.portamentoSeconds = std::clamp(c.portamentoSeconds, 0.0f, 4.0f);
        sub->setLivePatchSpec(spec);
    } else if (auto* off = std::get_if<audio::official::OfficialVoiceEngine>(&s->engine)) {
        off->setLiveSynthParams(c.unisonNum, c.ringModMix, c.portamentoSeconds);
    }
}

void DelugeApplicationShell::applyTrackFilterCmd(
    std::uint32_t trackId, float lpfCut, float lpfRes, float hpfCut, float hpfRes, bool dual) noexcept {
    auto* s = findTrackSlot(trackId);
    if (!s) return;
    s->liveCutoff = std::clamp(lpfCut, 0.02f, 0.99f);
    s->liveResonance = std::clamp(lpfRes, 0.0f, 0.92f);
    if (dual) {
        s->liveHpfCutoff = std::clamp(hpfCut, 0.0f, 0.98f);
        s->liveHpfResonance = std::clamp(hpfRes, 0.0f, 0.90f);
    }
    if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&s->engine)) {
        if (dual) sub->setLiveDualFilter(s->liveCutoff, s->liveResonance, s->liveHpfCutoff, s->liveHpfResonance);
        else sub->setLiveFilter(s->liveCutoff, s->liveResonance);
    } else if (auto* off = std::get_if<audio::official::OfficialVoiceEngine>(&s->engine)) {
        off->setLiveFilter01(s->liveCutoff, s->liveResonance, s->liveHpfCutoff, s->liveHpfResonance);
    }
}

void DelugeApplicationShell::applyIsrCommand(const IsrCommand& cmd) noexcept {
    auto routeAll = [&](std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) routeEventToTrack(schedBuf_[i]);
    };

    std::visit(Overloaded{
        [&](const LaunchSectionCmd& c) noexcept {
            if (auto sid = core::SectionId::create(c.sectionId)) {
                if (auto t = core::AbsoluteTick::create(std::max(c.targetTick, tickCursor_.value()))) {
                    (void)scheduler_.requestSectionLaunch(*sid, *t);
                }
            }
        },
        [&](const SetTrackMuteCmd& c) noexcept { applyTrackMuteCmd(c); },
        [&](const SetStutterCmd& c) noexcept {
            if (c.engage) (void)mixer_.stutterFx().engage(std::clamp<std::size_t>(c.loopFrames, 16u, 512u));
            else mixer_.stutterFx().disengage();
        },
        [&](const StopTransportCmd&) noexcept {
            releaseAllAuditions();
            if (scheduler_.playing()) {
                if (auto rel = scheduler_.stopInto(tickCursor_, schedBuf_)) routeAll(*rel);
            }
        },
        [&](const StartTransportCmd& c) noexcept {
            if (!scheduler_.playing()) {
                std::optional<core::SectionId> sec;
                if (c.sectionId) { if (auto sid = core::SectionId::create(*c.sectionId)) sec = *sid; }
                (void)scheduler_.startFromStopped(tickCursor_, sec);
            }
        },
        [&](const SetTempoBpmCmd& c) noexcept {
            if (auto nextBpm = core::BPM::create(std::clamp<std::uint16_t>(c.bpm, 20u, 300u))) clock_.bpm = *nextBpm;
        },
        [&](const SetTrackFilterCmd& c) noexcept { applyTrackFilterCmd(c.trackId, c.cutoffNormalized, c.resonanceNormalized, 0.0f, 0.0f, false); },
        [&](const SetTrackDualFilterCmd& c) noexcept { applyTrackFilterCmd(c.trackId, c.lpfCutoff, c.lpfResonance, c.hpfCutoff, c.hpfResonance, true); },
        [&](const SetTrackSynthParamsCmd& c) noexcept { applyTrackSynthParams(c); },
        [&](const SetTrackSidechainCmd& c) noexcept { if (auto* s = findTrackSlot(c.trackId)) s->sidechainSend = std::clamp(c.sidechainSend, 0.0f, 1.0f); },
        [&](const SetTrackArpCmd& c) noexcept {
            if (auto* s = findTrackSlot(c.trackId)) {
                if (c.config.mode == core::ArpMode::Off) s->arpeggiator.stopInto(tickCursor_, s->tickEvents, s->tickCount);
                s->arpeggiator.setConfig(c.config);
            }
        },
        [&](const SetSwingCmd& c) noexcept { if (auto sw = core::makeSwingSpec(c.amount, c.intervalTicks)) swing_ = *sw; },
        [&](const SetMetronomeCmd& c) noexcept { mixer_.metronomeFx().setEnabled(c.enabled); },
        [&](const SetTrackSoloCmd& c) noexcept { applyTrackSoloCmd(c); },
        [&](const SetInputMonitorCmd& c) noexcept { inputMonitorGain_ = std::clamp(c.gain, 0.0f, 1.0f); },
        [&](const SetResampleArmCmd& c) noexcept { if (c.armed) resampler_.arm(); else resampler_.disarm(); },
        [&](const SetFxRackCmd& c) noexcept { applyFxRackCmd(c); },
        [&](const SetKitAffectEntireCmd& c) noexcept { applyKitAffectEntireCmd(c); },
        [&](const RecordAutomationCmd& c) noexcept { applyRecordAutomationCmd(c); },
        [&](const AdjustTrackFxCmd& c) noexcept {
            if (auto* s = findTrackSlot(c.trackId)) { s->delaySend = std::clamp(c.delaySend, 0.0f, 0.80f); s->reverbSend = std::clamp(c.reverbSend, 0.0f, 0.80f); }
        },
        [&](const AuditionNoteOnCmd& c) noexcept { applyAudition(c.trackId, c.pitch, c.velocity, true); },
        [&](const AuditionNoteOffCmd& c) noexcept { applyAudition(c.trackId, c.pitch, 1u, false); },
        [&](const ReleaseAllAuditionCmd&) noexcept { releaseAllAuditions(); },
    }, cmd);
}

void DelugeApplicationShell::drainIsrCommands() noexcept {
    IsrCommand cmd{};
    while (commandQueue_.pop(cmd)) {
        ++stats_.commandsApplied;
        applyIsrCommand(cmd);
    }
}

bool DelugeApplicationShell::advanceSchedulerBlock(
    core::AbsoluteTick blockStartTick, core::AbsoluteTick endTick) noexcept {
    if (scheduler_.playing()) applyAutomationPlayback(blockStartTick);
    if (scheduler_.playing() && endTick.value() > tickCursor_.value()) {
        std::array<int, 32> tickets{};
        for (int& t : tickets) {
            std::uint32_t x = rngState_;
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            rngState_ = x;
            t = static_cast<int>(x % 20u);
        }
        auto stepRes = scheduler_.stepInto(
            tickCursor_, endTick, tickets, schedBuf_, core::SchedulingLimits{128, 16, 128});
        if (!stepRes) return false;
        stats_.eventsScheduled += stepRes->eventCount;
        for (std::size_t i = 0; i < stepRes->eventCount; ++i) routeEventToTrack(schedBuf_[i]);
        const std::uint64_t tpqn = std::max<std::uint64_t>(1u, clock_.ticksPerQuarter.value());
        const std::uint64_t curBeat = endTick.value() / tpqn;
        if (curBeat != lastBeatIndex_) {
            lastBeatIndex_ = curBeat;
            mixer_.sidechainFx().trigger();
            mixer_.metronomeFx().trigger((curBeat % 4u) == 0u);
        }
        for (auto& slot : tracks_) {
            if (slot.arpeggiator.config().mode != core::ArpMode::Off) {
                slot.arpeggiator.stepInto(blockStartTick, endTick, tickets[0], slot.tickEvents, slot.tickCount);
            }
        }
        tickCursor_ = endTick;
        return true;
    }
    if (!scheduler_.playing()) {
        for (auto& slot : tracks_) {
            if (slot.arpeggiator.config().mode != core::ArpMode::Off && endTick.value() > blockStartTick.value()) {
                slot.arpeggiator.stepInto(blockStartTick, endTick, 0, slot.tickEvents, slot.tickCount);
            }
        }
        tickCursor_ = endTick;
    }
    return true;
}

bool DelugeApplicationShell::renderTrackSlot(
    HydratedTrackSlot& slot,
    core::SampleFrame beginFrame,
    core::SampleFrame endFrame,
    std::size_t frameCount) noexcept {
    std::size_t sampCount = 0u;
    if (slot.tickCount > 0u) {
        auto mapped = core::rt::mapSampleEventsInto(
            clock_, std::span<const core::TimedEvent>{slot.tickEvents.data(), slot.tickCount}, slot.sampleEvents);
        if (!mapped) return false;
        sampCount = *mapped;
        for (std::size_t i = 0; i < sampCount; ++i) {
            auto& f = slot.sampleEvents[i].frame;
            if (swing_.amount != 0) {
                f = core::applySwingToSampleFrame(clock_, slot.tickEvents[i].tick, f, swing_);
            }
            if (f.value() < beginFrame.value()) f = beginFrame;
            if (f.value() >= endFrame.value()) f = *core::SampleFrame::create(endFrame.value() - 1u);
            if (i > 0u && f.value() < slot.sampleEvents[i - 1u].frame.value()) {
                f = slot.sampleEvents[i - 1u].frame;
            }
        }
    }
    const audio::StereoBufferView busView{
        std::span<float>{slot.busL.data(), frameCount}, std::span<float>{slot.busR.data(), frameCount}};
    const std::span<const core::SampleEvent> evSpan{slot.sampleEvents.data(), sampCount};

    bool rendered = false;
    if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&slot.engine)) {
        rendered = sub->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    } else if (auto* fm = std::get_if<audio::OriginalFmVoiceEngine>(&slot.engine)) {
        rendered = fm->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    } else if (auto* wt = std::get_if<audio::WavetableVoiceEngine>(&slot.engine)) {
        rendered = wt->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    } else if (auto* samp = std::get_if<audio::SampleVoiceEngine>(&slot.engine)) {
        rendered = samp->renderStereoBlock(beginFrame, endFrame, evSpan, sampleCache_, busView).has_value();
    } else if (auto* off = std::get_if<audio::official::OfficialVoiceEngine>(&slot.engine)) {
        rendered = off->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    }
    if (!rendered) return false;
    if (slot.trackToneGrit && !slot.trackToneGrit->processInPlace(busView)) return false;
    if (slot.trackModFx && !slot.trackModFx->processInPlace(busView)) return false;
    if (slot.trackDelay && !slot.trackDelay->processInPlace(busView)) return false;
    return true;
}

std::expected<void, ShellError> DelugeApplicationShell::processAudioIsrBlock(
    audio::StereoBufferView out) noexcept {
    return processAudioIsrBlockWithInput({}, out);
}

std::expected<void, ShellError> DelugeApplicationShell::processAudioIsrBlockWithInput(
    audio::StereoBufferView inputIn, audio::StereoBufferView out) noexcept {
    const std::size_t n = out.left.size();
    if (n == 0u || n > kHardwareBlockFrames || out.right.size() != n) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }
    for (auto& slot : tracks_) slot.tickCount = 0u;
    drainIsrCommands();

    const core::SampleFrame beginFrame = sampleCursor_;
    auto endFrame = core::SampleFrame::create(beginFrame.value() + n);
    if (!endFrame) return std::unexpected(ShellError::AudioBlockFailure);

    const core::AbsoluteTick blockStartTick = tickCursor_;
    const std::uint64_t ticksPerMin =
        static_cast<std::uint64_t>(clock_.bpm.value()) *
        static_cast<std::uint64_t>(clock_.ticksPerQuarter.value());
    tickPhaseNum_ += static_cast<std::uint64_t>(n) * ticksPerMin;
    const std::uint64_t tickDelta = tickPhaseNum_ / samplesPerMinuteDen_;
    tickPhaseNum_ %= samplesPerMinuteDen_;
    auto endTick = core::AbsoluteTick::create(blockStartTick.value() + tickDelta);
    if (!endTick) return std::unexpected(ShellError::AudioBlockFailure);

    clock_.tickOrigin = blockStartTick;
    clock_.sampleOrigin = beginFrame;

    if (!advanceSchedulerBlock(blockStartTick, *endTick)) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }

    std::array<audio::StereoBusInput, kMaxHydratedTracks + 1u> buses{};
    std::size_t busCount = 0u;
    for (auto& slot : tracks_) {
        if (!renderTrackSlot(slot, beginFrame, *endFrame, n)) return std::unexpected(ShellError::AudioBlockFailure);
        buses[busCount++] = audio::StereoBusInput{
            std::span<const float>{slot.busL.data(), n}, std::span<const float>{slot.busR.data(), n},
            slot.gain, slot.pan, slot.delaySend, slot.reverbSend, slot.sidechainSend};
    }
    if (inputMonitorGain_ > 0.001f && inputIn.left.size() >= n && inputIn.right.size() >= n) {
        buses[busCount++] = audio::StereoBusInput{
            inputIn.left.subspan(0, n), inputIn.right.subspan(0, n),
            inputMonitorGain_, 0.0f, 0.0f, 0.0f, 0.0f};
    }

    if (busCount == 0u) {
        std::fill(out.left.begin(), out.left.end(), 0.0f);
        std::fill(out.right.begin(), out.right.end(), 0.0f);
    } else if (!mixer_.mixAndProcess(std::span<const audio::StereoBusInput>{buses.data(), busCount}, out)) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }
    if (resampler_.armed()) resampler_.captureBlock(out);

    sampleCursor_ = *endFrame;
    ++stats_.blocksProcessed;
    stats_.framesRendered += n;
    return {};
}

std::expected<std::string, ShellError> DelugeApplicationShell::saveSongSandboxed(
    std::string_view requestedPath, PlatformStorageBackend& storage) const {
    auto safePath = sdPolicy_.redirectSavePath(requestedPath);
    if (!safePath) return std::unexpected(ShellError::SdPolicyViolation);
    auto verifiedWrite = sdPolicy_.validateWrite(*safePath);
    if (!verifiedWrite) return std::unexpected(ShellError::SdPolicyViolation);

    auto xml = persistence::exportOfficialSongXml(editor_.project(), trackPatches_);
    if (!xml) return std::unexpected(ShellError::PersistenceFailure);
    if (!storage.writeTextFile(*verifiedWrite, *xml)) return std::unexpected(ShellError::StorageFailure);
    return *verifiedWrite;
}

std::expected<persistence::ImportedSong, ShellError> DelugeApplicationShell::loadSongReadOnly(
    std::string_view requestedPath, const PlatformStorageBackend& storage) const {
    auto safePath = sdPolicy_.validateRead(requestedPath);
    if (!safePath) return std::unexpected(ShellError::SdPolicyViolation);
    auto xml = storage.readTextFile(*safePath);
    if (!xml) return std::unexpected(ShellError::StorageFailure);
    auto imported = persistence::importOfficialSongXml(*xml);
    if (!imported) return std::unexpected(ShellError::PersistenceFailure);
    return std::move(*imported);
}

} // namespace deluge::adapters::platform
