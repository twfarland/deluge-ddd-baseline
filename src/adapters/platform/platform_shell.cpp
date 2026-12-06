// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <numeric>

namespace deluge::adapters::platform {
namespace {

std::uint64_t framesToTickFloor(
    std::uint64_t frames, std::uint64_t num, std::uint64_t den) noexcept {
    const std::uint64_t q = frames / den;
    const std::uint64_t r = frames % den;
    return q * num + (r * num) / den;
}

std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

audio::Waveform parseOscWaveform(std::string_view oscType, audio::Waveform fallback) noexcept {
    const std::string lower = toLowerAscii(oscType);
    if (lower.find("square") != std::string::npos || lower.find("pulse") != std::string::npos) {
        return audio::Waveform::Square;
    }
    if (lower.find("tri") != std::string::npos) return audio::Waveform::Triangle;
    if (lower.find("sine") != std::string::npos) return audio::Waveform::Sine;
    if (lower.find("saw") != std::string::npos) return audio::Waveform::Saw;
    return fallback;
}

float mapDelugeSignedParam01(std::int32_t raw, bool hasValue, float fallback) noexcept {
    if (!hasValue && raw == 0) return fallback;
    // Official Deluge XML stores normalized params in [-2147483648, +2147483647].
    const double norm = (static_cast<double>(raw) + 2147483648.0) / 4294967295.0;
    return std::clamp(static_cast<float>(norm), 0.0f, 1.0f);
}

std::uint32_t mapEnvFrames(std::int32_t raw, std::uint32_t minFrames, std::uint32_t maxFrames, std::uint32_t fallback) noexcept {
    if (raw == 0) return fallback;
    const float n = mapDelugeSignedParam01(raw, true, 0.25f);
    const float shaped = n * n;
    return minFrames + static_cast<std::uint32_t>(shaped * static_cast<float>(maxFrames - minFrames));
}

std::vector<float> buildBuiltInWavetable() {
    std::vector<float> data(256, 0.0f);
    for (std::size_t i = 0; i < 64; ++i) {
        const double ph = static_cast<double>(i) / 64.0;
        data[i] = static_cast<float>(std::sin(6.283185307179586 * ph));
        data[64 + i] = static_cast<float>(2.0 * ph - 1.0);
        data[128 + i] = (ph < 0.5) ? 0.85f : -0.85f;
        data[192 + i] = static_cast<float>(std::sin(6.283185307179586 * ph) * 0.6 + std::sin(18.84955592153876 * ph) * 0.3);
    }
    return data;
}

std::vector<float> synthesizeFallbackDrum(std::size_t rowIndex, std::uint32_t sampleRate) {
    const std::size_t frames = std::max<std::size_t>(512u, sampleRate / 12u);
    std::vector<float> pcm(frames, 0.0f);
    std::uint32_t noise = 0x9E3779B9u ^ static_cast<std::uint32_t>(rowIndex * 2654435761u);
    const std::size_t flavor = rowIndex % 4u;
    double phase = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sampleRate);
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        const double white = (static_cast<double>(noise & 0xFFFFu) / 32768.0) - 1.0;
        if (flavor == 0u) {
            // Kick: fast pitch sweep 140 Hz -> 48 Hz
            const double freq = 48.0 + 95.0 * std::exp(-t * 32.0);
            phase += 6.283185307179586 * freq / static_cast<double>(sampleRate);
            pcm[i] = static_cast<float>(std::sin(phase) * std::exp(-t * 14.0) * 0.9);
        } else if (flavor == 1u) {
            // Snare: body tone + crisp noise burst
            phase += 6.283185307179586 * 195.0 / static_cast<double>(sampleRate);
            pcm[i] = static_cast<float>((std::sin(phase) * 0.45 + white * 0.55) * std::exp(-t * 22.0));
        } else if (flavor == 2u) {
            // Closed hat: tight high-energy noise tick
            pcm[i] = static_cast<float>(white * std::exp(-t * 65.0) * 0.65);
        } else {
            // Perc tom / rim
            const double freq = 240.0 + 160.0 * std::exp(-t * 45.0);
            phase += 6.283185307179586 * freq / static_cast<double>(sampleRate);
            pcm[i] = static_cast<float>(std::sin(phase) * std::exp(-t * 24.0) * 0.75);
        }
    }
    return pcm;
}

std::optional<core::media::SampleAssetMetadata> registerWavOrFallback(
    std::string_view samplePath,
    std::size_t fallbackFlavor,
    core::SampleRate sampleRate,
    const SdPathPolicy& sdPolicy,
    const PlatformStorageBackend* storage,
    media::ClusterSampleCache& cache,
    std::uint32_t& nextAssetId,
    std::size_t& wavLoaded,
    std::size_t& fallbackLoaded) {
    if (storage != nullptr && !samplePath.empty()) {
        if (auto safePath = sdPolicy.validateRead(samplePath)) {
            if (auto bytes = storage->readBinaryFile(*safePath)) {
                if (auto wav = media::decodeWavBytes(*bytes)) {
                    auto aid = core::media::AssetId::create(nextAssetId++);
                    auto sr = core::SampleRate::create(wav->sampleRate);
                    auto total = core::SampleFrame::create(wav->monoSamples.size());
                    if (aid && sr && total) {
                        const core::media::SampleAssetMetadata meta{*aid, *sr, 1u, *total};
                        if (cache.registerBackingAsset(meta, wav->monoSamples).has_value()) {
                            ++wavLoaded;
                            return meta;
                        }
                    }
                }
            }
        }
    }

    auto aid = core::media::AssetId::create(nextAssetId++);
    auto pcm = synthesizeFallbackDrum(fallbackFlavor, sampleRate.value());
    auto total = core::SampleFrame::create(pcm.size());
    if (!aid || !total) return std::nullopt;
    const core::media::SampleAssetMetadata meta{*aid, sampleRate, 1u, *total};
    if (!cache.registerBackingAsset(meta, pcm).has_value()) return std::nullopt;
    ++fallbackLoaded;
    return meta;
}

std::vector<persistence::ImportedPatchSummary> ensureDefaultTrackPatches(
    const core::Project& project,
    std::vector<persistence::ImportedPatchSummary> trackPatches) {
    if (!trackPatches.empty() || project.tracks().empty()) return trackPatches;
    trackPatches.reserve(project.tracks().size());
    for (std::size_t i = 0; i < project.tracks().size(); ++i) {
        persistence::ImportedPatchSummary p{};
        p.name = "Track" + std::to_string(i + 1u);
        p.osc1Type = (i == 1u && project.tracks()[i].kind() == core::TrackKind::Synth) ? "fm" : "saw";
        trackPatches.push_back(std::move(p));
    }
    return trackPatches;
}

std::expected<audio::SampleVoiceEngine, ShellError> buildSampleKitEngine(
    const core::Track& track,
    const persistence::ImportedPatchSummary& patch,
    std::size_t trackIndex,
    core::SampleRate sampleRate,
    core::SampleFrame originFrame,
    const SdPathPolicy& sdPolicy,
    const PlatformStorageBackend* sampleStorage,
    media::ClusterSampleCache& cache,
    std::uint32_t& nextAssetId,
    std::size_t& wavLoaded,
    std::size_t& fallbackLoaded) {
    std::vector<audio::MultisampleZone> zones;
    if (track.kind() == core::TrackKind::Kit) {
        std::vector<std::int32_t> kitPitches;
        for (const auto& cd : track.clips()) {
            if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
                for (const auto& row : kc->rows()) {
                    const auto p = row.triggerPitch().value();
                    if (std::find(kitPitches.begin(), kitPitches.end(), p) == kitPitches.end()) {
                        kitPitches.push_back(p);
                    }
                }
            }
        }
        if (kitPitches.empty()) kitPitches.push_back(36);
        for (std::size_t r = 0; r < kitPitches.size(); ++r) {
            const std::string_view sp =
                (r < patch.drumSamplePaths.size()) ? std::string_view(patch.drumSamplePaths[r]) : std::string_view{};
            auto meta = registerWavOrFallback(
                sp, r, sampleRate, sdPolicy, sampleStorage, cache, nextAssetId, wavLoaded, fallbackLoaded);
            if (!meta) return std::unexpected(ShellError::InitFailed);
            zones.push_back(audio::MultisampleZone{
                kitPitches[r], kitPitches[r], kitPitches[r], *meta,
                audio::SamplePlayMode::Once, 0u, meta->totalFrames.value(), 1.0f, 0.9f, 0.0f});
        }
    } else {
        auto meta = registerWavOrFallback(
            patch.samplePath, trackIndex, sampleRate, sdPolicy, sampleStorage, cache, nextAssetId, wavLoaded, fallbackLoaded);
        if (!meta) return std::unexpected(ShellError::InitFailed);
        zones.push_back(audio::MultisampleZone{
            0, 127, 60, *meta, audio::SamplePlayMode::Cut, 0u, meta->totalFrames.value(), 1.0f, 0.85f, 0.0f});
    }

    auto sampEng = audio::SampleVoiceEngine::create(sampleRate, zones, 8, originFrame);
    if (!sampEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*sampEng);
}

std::expected<audio::OriginalFmVoiceEngine, ShellError> buildFmEngine(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    core::SampleFrame originFrame) {
    audio::OriginalFmPatchSpec fmSpec{};
    fmSpec.ampEnv.attackFrames = mapEnvFrames(patch.attack, 4u, 2048u, 16u);
    fmSpec.ampEnv.decayFrames = mapEnvFrames(patch.decay, 16u, 8192u, 64u);
    fmSpec.ampEnv.sustainLevel = mapDelugeSignedParam01(patch.sustain, false, 0.7f);
    fmSpec.ampEnv.releaseFrames = mapEnvFrames(patch.release, 16u, 4096u, 96u);
    auto fmPatch = audio::OriginalFmPatch::create(fmSpec);
    if (!fmPatch) return std::unexpected(ShellError::InitFailed);
    auto fmEng = audio::OriginalFmVoiceEngine::create(sampleRate, *fmPatch, 8, originFrame);
    if (!fmEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*fmEng);
}

std::expected<audio::WavetableVoiceEngine, ShellError> buildWavetableEngine(
    std::span<const float> builtInWt,
    core::SampleRate sampleRate,
    core::SampleFrame originFrame) {
    auto wtAsset = audio::WavetableAsset::create(4, 64, builtInWt);
    auto wtPatch = audio::WavetablePatch::create(audio::WavetablePatchSpec{});
    if (!wtAsset || !wtPatch) return std::unexpected(ShellError::InitFailed);
    auto wtEng = audio::WavetableVoiceEngine::create(sampleRate, *wtAsset, *wtPatch, 8, originFrame);
    if (!wtEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*wtEng);
}

std::expected<audio::SubtractiveVoiceEngine, ShellError> buildSubtractiveEngine(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    core::SampleFrame originFrame) {
    audio::SubtractivePatchSpec subSpec{};
    subSpec.osc1.waveform = parseOscWaveform(patch.osc1Type, audio::Waveform::Saw);
    subSpec.osc2.waveform = parseOscWaveform(patch.osc2Type, audio::Waveform::Square);
    subSpec.ampEnv.attackFrames = mapEnvFrames(patch.attack, 4u, 2048u, 16u);
    subSpec.ampEnv.decayFrames = mapEnvFrames(patch.decay, 16u, 8192u, 48u);
    subSpec.ampEnv.sustainLevel = mapDelugeSignedParam01(patch.sustain, false, 0.7f);
    subSpec.ampEnv.releaseFrames = mapEnvFrames(patch.release, 16u, 4096u, 64u);
    subSpec.cutoffNormalized = std::clamp(
        mapDelugeSignedParam01(patch.lpfFrequency, patch.hasLpfFrequency, 0.72f), 0.08f, 0.98f);
    subSpec.resonanceNormalized = std::clamp(
        mapDelugeSignedParam01(patch.lpfResonance, patch.hasLpfResonance, 0.18f), 0.0f, 0.85f);
    subSpec.modRoutes[0] = {audio::ModSource::Env2, audio::ModDest::Cutoff, 0.30f};
    subSpec.modRoutes[1] = {audio::ModSource::Lfo1, audio::ModDest::Pan, 0.18f};
    subSpec.modRouteCount = 2;
    auto subPatch = audio::SubtractivePatch::create(subSpec);
    if (!subPatch) return std::unexpected(ShellError::InitFailed);
    auto subEng = audio::SubtractiveVoiceEngine::create(sampleRate, *subPatch, 8, originFrame);
    if (!subEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*subEng);
}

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
    : project_(std::move(project)),
      trackPatches_(std::move(trackPatches)),
      sdPolicy_(std::move(sdPolicy)),
      clock_(clock),
      scheduler_(std::move(scheduler)),
      sampleCache_(std::move(sampleCache)),
      tracks_(std::move(tracks)),
      mixer_(std::move(mixer)),
      wavSamplesLoaded_(wavSamplesLoaded),
      synthFallbackSamples_(synthFallbackSamples) {
    recomputeClockRatio();

    const core::TimedEvent dummyTick{
        *core::AbsoluteTick::create(0), core::EventKind::Off,
        {*core::ActivationId::create(1), *core::NoteId::create(1), *core::AbsoluteTick::create(0)},
        *core::Pitch::create(60), *core::Velocity::create(1)};
    const core::TrackTimedEvent dummyTrack{
        *core::TrackId::create(1), *core::ClipId::create(1), std::nullopt, dummyTick};
    schedBuf_.assign(128, dummyTrack);
}

void DelugeApplicationShell::recomputeClockRatio() noexcept {
    const std::uint64_t rawNum =
        static_cast<std::uint64_t>(clock_.bpm.value()) * static_cast<std::uint64_t>(clock_.ticksPerQuarter.value());
    const std::uint64_t rawDen = 60ULL * static_cast<std::uint64_t>(clock_.rate.value());
    const std::uint64_t g = std::gcd(rawNum, rawDen);
    ticksPerMinuteNum_ = rawNum / g;
    samplesPerMinuteDen_ = rawDen / g;
}

std::expected<DelugeApplicationShell::HydratedTrackSlot, ShellError>
DelugeApplicationShell::hydrateTrackSlot(
    const core::Track& tr,
    const persistence::ImportedPatchSummary& patch,
    std::size_t trackIndex,
    std::size_t totalTracks,
    float busGainScale,
    std::span<const float> builtInWt,
    core::SampleRate sampleRate,
    core::SampleFrame originFrame,
    const SdPathPolicy& sdPolicy,
    const PlatformStorageBackend* sampleStorage,
    media::ClusterSampleCache& cache,
    std::uint32_t& nextAssetId,
    std::size_t& wavLoaded,
    std::size_t& fallbackLoaded,
    const core::TimedEvent& dummyTick,
    const core::SampleEvent& dummySample) {
    const std::string modeLower = toLowerAscii(patch.mode);
    const std::string osc1Lower = toLowerAscii(patch.osc1Type);
    const float defaultPan = (totalTracks <= 1u)
        ? 0.0f
        : -0.35f + 0.70f * (static_cast<float>(trackIndex) / static_cast<float>(totalTracks - 1u));
    const float gain = patch.hasVolume
        ? std::clamp(busGainScale * (0.25f + 1.25f * mapDelugeSignedParam01(patch.volume, true, 0.75f)), 0.1f, 0.95f)
        : busGainScale;
    const float pan = patch.hasPan
        ? std::clamp(mapDelugeSignedParam01(patch.pan, true, 0.5f) * 2.0f - 1.0f, -0.95f, 0.95f)
        : defaultPan;
    const float cutoff01 = std::clamp(mapDelugeSignedParam01(patch.lpfFrequency, patch.hasLpfFrequency, 0.72f), 0.08f, 0.98f);
    const float res01 = std::clamp(mapDelugeSignedParam01(patch.lpfResonance, patch.hasLpfResonance, 0.18f), 0.0f, 0.85f);

    HydratedTrackSlot slot{
        tr.id(), HydratedEngineKind::Subtractive,
        audio::SubtractiveVoiceEngine(*audio::SubtractiveVoiceEngine::create(
            sampleRate, *audio::SubtractivePatch::create(audio::SubtractivePatchSpec{}), 1, originFrame)),
        gain, pan, 0.15f, 0.20f, cutoff01, res01, false, {}, {}, 0u, {}, {}};

    if (tr.kind() == core::TrackKind::Kit || osc1Lower == "sample" || !patch.samplePath.empty()) {
        auto eng = buildSampleKitEngine(
            tr, patch, trackIndex, sampleRate, originFrame, sdPolicy, sampleStorage,
            cache, nextAssetId, wavLoaded, fallbackLoaded);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::SampleKit;
        slot.engine.emplace<audio::SampleVoiceEngine>(std::move(*eng));
        slot.delaySend = 0.08f;
        slot.reverbSend = 0.12f;
    } else if (modeLower == "fm" || osc1Lower == "fm") {
        auto eng = buildFmEngine(patch, sampleRate, originFrame);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Fm;
        slot.engine.emplace<audio::OriginalFmVoiceEngine>(std::move(*eng));
        slot.delaySend = 0.14f;
    } else if (osc1Lower == "wavetable") {
        auto eng = buildWavetableEngine(builtInWt, sampleRate, originFrame);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Wavetable;
        slot.engine.emplace<audio::WavetableVoiceEngine>(std::move(*eng));
        slot.reverbSend = 0.22f;
    } else {
        auto eng = buildSubtractiveEngine(patch, sampleRate, originFrame);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Subtractive;
        slot.engine.emplace<audio::SubtractiveVoiceEngine>(std::move(*eng));
    }

    if (patch.hasDelayFeedback) {
        slot.delaySend = std::clamp(mapDelugeSignedParam01(patch.delayFeedback, true, 0.15f) * 0.65f, 0.0f, 0.65f);
    }
    if (patch.hasReverbAmount) {
        slot.reverbSend = std::clamp(mapDelugeSignedParam01(patch.reverbAmount, true, 0.20f) * 0.70f, 0.0f, 0.70f);
    }
    slot.tickEvents.assign(64, dummyTick);
    slot.sampleEvents.assign(64, dummySample);
    return slot;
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
    trackPatches = ensureDefaultTrackPatches(project, std::move(trackPatches));

    auto sched = core::RtProjectScheduler::create(project, 16, 128);
    if (!sched) return std::unexpected(ShellError::InitFailed);

    const auto originTick = *core::AbsoluteTick::create(0);
    const auto originFrame = *core::SampleFrame::create(0);
    if (!project.sections().empty() && !sched->startFromStopped(originTick, project.sections().front().id())) {
        return std::unexpected(ShellError::InitFailed);
    }

    auto cache = media::ClusterSampleCache::create(256, 32);
    if (!cache) return std::unexpected(ShellError::InitFailed);

    const core::TimedEvent dummyTick{
        originTick, core::EventKind::Off,
        {*core::ActivationId::create(1), *core::NoteId::create(1), originTick},
        *core::Pitch::create(60), *core::Velocity::create(1)};
    const core::SampleEvent dummySample{
        originFrame, core::EventKind::Off, dummyTick.identity, dummyTick.pitch, dummyTick.velocity};

    std::vector<HydratedTrackSlot> hydrated;
    hydrated.reserve(project.tracks().size());
    std::uint32_t nextAssetId = 1;
    std::size_t wavLoaded = 0;
    std::size_t fallbackLoaded = 0;
    const auto builtInWt = buildBuiltInWavetable();
    const std::size_t trackCount = std::max<std::size_t>(1u, project.tracks().size());
    const float busGainScale = std::clamp(1.1f / std::sqrt(static_cast<float>(trackCount)), 0.25f, 0.75f);

    const persistence::ImportedPatchSummary emptyPatch{};
    for (std::size_t ti = 0; ti < project.tracks().size(); ++ti) {
        const auto& patch = (ti < trackPatches.size()) ? trackPatches[ti] : emptyPatch;
        auto slot = hydrateTrackSlot(
            project.tracks()[ti], patch, ti, project.tracks().size(), busGainScale,
            builtInWt, sampleRate, originFrame, sdPolicy, sampleStorage,
            *cache, nextAssetId, wavLoaded, fallbackLoaded, dummyTick, dummySample);
        if (!slot) return std::unexpected(slot.error());
        hydrated.push_back(std::move(*slot));
    }

    auto mixer = audio::StereoMasterMixer::create(sampleRate, kHardwareBlockFrames, 2048, 512);
    if (!mixer) return std::unexpected(ShellError::InitFailed);

    const core::SampleClock clock{sampleRate, bpm, tpqn, originTick, originFrame};
    return DelugeApplicationShell(
        std::move(project), std::move(trackPatches), std::move(sdPolicy),
        clock, std::move(*sched), std::move(*cache), std::move(hydrated),
        std::move(*mixer), wavLoaded, fallbackLoaded);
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

    SongLoadSummary summary{};
    summary.firmwareVersion = imported->firmwareVersion;
    summary.bpm = bpm->value();
    summary.diagnostics = imported->diagnostics;

    auto shell = DelugeApplicationShell::create(
        std::move(imported->project),
        std::move(imported->trackPatches),
        sampleRate,
        *bpm,
        tpqn,
        std::move(sdPolicy),
        &storage);
    if (!shell) return std::unexpected(shell.error());

    summary.hydratedTracks = shell->hydratedTrackCount();
    summary.wavSamplesLoaded = shell->wavSamplesLoadedCount();
    summary.synthFallbackSamples = shell->synthFallbackSamplesCount();
    return std::make_pair(std::move(*shell), std::move(summary));
}

std::optional<HydratedEngineKind> DelugeApplicationShell::hydratedEngineKind(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return std::nullopt;
    return tracks_[trackIndex].kind;
}

std::optional<core::TrackId> DelugeApplicationShell::trackIdAt(std::size_t trackIndex) const noexcept {
    if (trackIndex >= tracks_.size()) return std::nullopt;
    return tracks_[trackIndex].trackId;
}

bool DelugeApplicationShell::isTrackMuted(std::size_t trackIndex) const noexcept {
    return trackIndex < tracks_.size() && tracks_[trackIndex].muted;
}

float DelugeApplicationShell::trackCutoffNormalized(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].liveCutoff : 0.72f;
}

float DelugeApplicationShell::trackResonanceNormalized(std::size_t trackIndex) const noexcept {
    return (trackIndex < tracks_.size()) ? tracks_[trackIndex].liveResonance : 0.18f;
}

std::expected<void, ShellError> DelugeApplicationShell::enqueueIsrCommand(IsrCommand cmd) noexcept {
    if (!commandQueue_.push(cmd)) {
        return std::unexpected(ShellError::CommandQueueFull);
    }
    return {};
}

void DelugeApplicationShell::routeEventToTrack(const core::TrackTimedEvent& tev) noexcept {
    for (auto& slot : tracks_) {
        if (slot.trackId == tev.track) {
            if (slot.tickCount < slot.tickEvents.size()) {
                slot.tickEvents[slot.tickCount++] = tev.event;
            }
            return;
        }
    }
}

void DelugeApplicationShell::applyAuditionCommand(const IsrCommand& cmd, bool isNoteOn) noexcept {
    const auto rawPitch = static_cast<std::int32_t>(cmd.paramTick & 0x7Fu);
    const auto rawVel = std::clamp<std::uint32_t>(
        static_cast<std::uint32_t>((cmd.paramTick >> 8u) & 0x7Fu), 1u, 127u);
    auto pitch = core::Pitch::create(rawPitch);
    auto vel = core::Velocity::create(isNoteOn ? rawVel : 1u);
    auto act = core::ActivationId::create(0x70000000u + static_cast<std::uint32_t>(rawPitch));
    auto nid = core::NoteId::create(0x70000000u + static_cast<std::uint32_t>(rawPitch));
    if (!pitch || !vel || !act || !nid) return;

    const core::TimedEvent ev{
        tickCursor_,
        isNoteOn ? core::EventKind::On : core::EventKind::Off,
        core::EventIdentity{*act, *nid, *core::AbsoluteTick::create(0)},
        *pitch,
        *vel};
    for (auto& slot : tracks_) {
        if (slot.trackId.value() == cmd.targetId || (cmd.targetId == 0u && !tracks_.empty())) {
            if (slot.tickCount < slot.tickEvents.size()) {
                slot.tickEvents[slot.tickCount++] = ev;
            }
            return;
        }
    }
}

void DelugeApplicationShell::applyTrackParamCommand(const IsrCommand& cmd) noexcept {
    for (auto& slot : tracks_) {
        if (slot.trackId.value() != cmd.targetId) continue;
        const float lo = std::clamp(static_cast<float>(cmd.paramTick & 0xFFFFu) / 1000.0f, 0.0f, 1.0f);
        const float hi = std::clamp(static_cast<float>((cmd.paramTick >> 16u) & 0xFFFFu) / 1000.0f, 0.0f, 1.0f);
        if (cmd.kind == IsrCommandKind::SetTrackFilter) {
            slot.liveCutoff = std::clamp(lo, 0.02f, 0.99f);
            slot.liveResonance = std::clamp(hi, 0.0f, 0.92f);
            if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&slot.engine)) {
                sub->setLiveFilter(slot.liveCutoff, slot.liveResonance);
            }
        } else if (cmd.kind == IsrCommandKind::AdjustTrackFx) {
            slot.delaySend = std::clamp(lo, 0.0f, 0.80f);
            slot.reverbSend = std::clamp(hi, 0.0f, 0.80f);
        }
        return;
    }
}

void DelugeApplicationShell::drainIsrCommands() noexcept {
    auto routeAll = [&](std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) routeEventToTrack(schedBuf_[i]);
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
                    for (auto& s : tracks_) {
                        if (s.trackId == *tid) { s.muted = cmd.flag; break; }
                    }
                    if (auto rel = scheduler_.setTrackMuteInto(*tid, cmd.flag, tickCursor_, schedBuf_)) {
                        routeAll(*rel);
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
                    if (auto rel = scheduler_.stopInto(tickCursor_, schedBuf_)) routeAll(*rel);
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
            case IsrCommandKind::SetTempoBpm: {
                const auto clamped = static_cast<std::uint16_t>(std::clamp<std::uint32_t>(cmd.targetId, 20u, 300u));
                if (auto nextBpm = core::BPM::create(clamped)) {
                    clock_.tickOrigin = tickCursor_;
                    clock_.sampleOrigin = sampleCursor_;
                    clock_.bpm = *nextBpm;
                    recomputeClockRatio();
                }
                break;
            }
            case IsrCommandKind::SetTrackFilter:
            case IsrCommandKind::AdjustTrackFx:
                applyTrackParamCommand(cmd);
                break;
            case IsrCommandKind::AuditionNoteOn:
                applyAuditionCommand(cmd, true);
                break;
            case IsrCommandKind::AuditionNoteOff:
                applyAuditionCommand(cmd, false);
                break;
        }
    }
}

bool DelugeApplicationShell::renderTrackSlot(
    HydratedTrackSlot& slot,
    core::SampleFrame beginFrame,
    core::SampleFrame endFrame,
    std::size_t frameCount) noexcept {
    std::size_t sampCount = 0u;
    if (slot.tickCount > 0u) {
        auto mapped = core::rt::mapSampleEventsInto(
            clock_,
            std::span<const core::TimedEvent>{slot.tickEvents.data(), slot.tickCount},
            slot.sampleEvents);
        if (!mapped) return false;
        sampCount = *mapped;
        for (std::size_t i = 0; i < sampCount; ++i) {
            auto& f = slot.sampleEvents[i].frame;
            if (f.value() < beginFrame.value()) f = beginFrame;
            if (f.value() >= endFrame.value()) f = *core::SampleFrame::create(endFrame.value() - 1u);
        }
    }

    const audio::StereoBufferView busView{
        std::span<float>{slot.busL.data(), frameCount},
        std::span<float>{slot.busR.data(), frameCount}};
    const std::span<const core::SampleEvent> evSpan{slot.sampleEvents.data(), sampCount};

    if (auto* sub = std::get_if<audio::SubtractiveVoiceEngine>(&slot.engine)) {
        return sub->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    }
    if (auto* fm = std::get_if<audio::OriginalFmVoiceEngine>(&slot.engine)) {
        return fm->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    }
    if (auto* wt = std::get_if<audio::WavetableVoiceEngine>(&slot.engine)) {
        return wt->renderStereoBlock(beginFrame, endFrame, evSpan, busView).has_value();
    }
    if (auto* samp = std::get_if<audio::SampleVoiceEngine>(&slot.engine)) {
        return samp->renderStereoBlock(beginFrame, endFrame, evSpan, sampleCache_, busView).has_value();
    }
    return false;
}

std::expected<void, ShellError> DelugeApplicationShell::processAudioIsrBlock(
    audio::StereoBufferView out) noexcept {
    const std::size_t n = out.left.size();
    if (n == 0u || n > kHardwareBlockFrames || out.right.size() != n) {
        return std::unexpected(ShellError::AudioBlockFailure);
    }

    for (auto& slot : tracks_) slot.tickCount = 0u;
    drainIsrCommands();

    const core::SampleFrame beginFrame = sampleCursor_;
    auto endFrame = core::SampleFrame::create(beginFrame.value() + n);
    if (!endFrame) return std::unexpected(ShellError::AudioBlockFailure);

    const std::uint64_t relFrames =
        (endFrame->value() >= clock_.sampleOrigin.value()) ? (endFrame->value() - clock_.sampleOrigin.value()) : 0u;
    const std::uint64_t endTickVal = clock_.tickOrigin.value() +
        framesToTickFloor(relFrames, ticksPerMinuteNum_, samplesPerMinuteDen_);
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
            tickCursor_, *endTick, tickets, schedBuf_, core::SchedulingLimits{128, 16, 128});
        if (!stepRes) return std::unexpected(ShellError::AudioBlockFailure);
        stats_.eventsScheduled += stepRes->eventCount;
        for (std::size_t i = 0; i < stepRes->eventCount; ++i) routeEventToTrack(schedBuf_[i]);
        tickCursor_ = *endTick;
    } else if (!scheduler_.playing()) {
        tickCursor_ = *endTick;
    }

    std::array<audio::StereoBusInput, kMaxHydratedTracks> buses{};
    std::size_t busCount = 0u;
    for (auto& slot : tracks_) {
        if (!renderTrackSlot(slot, beginFrame, *endFrame, n)) {
            return std::unexpected(ShellError::AudioBlockFailure);
        }
        buses[busCount++] = audio::StereoBusInput{
            std::span<const float>{slot.busL.data(), n},
            std::span<const float>{slot.busR.data(), n},
            slot.gain, slot.pan, slot.delaySend, slot.reverbSend};
    }

    if (busCount == 0u) {
        std::fill(out.left.begin(), out.left.end(), 0.0f);
        std::fill(out.right.begin(), out.right.end(), 0.0f);
    } else if (!mixer_.mixAndProcess(std::span<const audio::StereoBusInput>{buses.data(), busCount}, out)) {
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
