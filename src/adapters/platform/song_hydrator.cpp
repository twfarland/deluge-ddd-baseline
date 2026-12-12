// SPDX-License-Identifier: GPL-3.0-or-later
#include "song_hydrator.hpp"
#include "platform_shell.hpp"
#include "wav_codec.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace deluge::adapters::platform {
namespace {

struct HydrationContext final {
    core::SampleRate sampleRate;
    core::SampleFrame originFrame;
    const SdPathPolicy& sdPolicy;
    const PlatformStorageBackend* storage;
    media::ClusterSampleCache& cache;
    std::span<const float> builtInWt;
    core::TimedEvent dummyTick;
    core::SampleEvent dummySample;
    float busGainScale{0.55f};
    std::size_t totalTracks{1};
    std::uint32_t nextAssetId{1};
    std::size_t wavLoaded{0};
    std::size_t fallbackLoaded{0};
};

std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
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

float mapSignedParam01(std::optional<std::int32_t> raw, float fallback) noexcept {
    if (!raw) return fallback;
    const double norm = (static_cast<double>(*raw) + 2147483648.0) / 4294967295.0;
    return std::clamp(static_cast<float>(norm), 0.0f, 1.0f);
}

std::uint32_t mapEnvFrames(
    std::int32_t raw, std::uint32_t minFrames, std::uint32_t maxFrames, std::uint32_t fallback) noexcept {
    if (raw == 0) return fallback;
    const float n = mapSignedParam01(raw, 0.25f);
    return minFrames + static_cast<std::uint32_t>((n * n) * static_cast<float>(maxFrames - minFrames));
}

std::vector<float> buildBuiltInWavetable() {
    std::vector<float> data(256, 0.0f);
    for (std::size_t i = 0; i < 64; ++i) {
        const double ph = static_cast<double>(i) / 64.0;
        data[i] = static_cast<float>(std::sin(6.283185307179586 * ph));
        data[64 + i] = static_cast<float>(2.0 * ph - 1.0);
        data[128 + i] = (ph < 0.5) ? 0.85f : -0.85f;
        data[192 + i] = static_cast<float>(
            std::sin(6.283185307179586 * ph) * 0.6 + std::sin(18.84955592153876 * ph) * 0.3);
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
            const double freq = 48.0 + 95.0 * std::exp(-t * 32.0);
            phase += 6.283185307179586 * freq / static_cast<double>(sampleRate);
            pcm[i] = static_cast<float>(std::sin(phase) * std::exp(-t * 14.0) * 0.9);
        } else if (flavor == 1u) {
            phase += 6.283185307179586 * 195.0 / static_cast<double>(sampleRate);
            pcm[i] = static_cast<float>((std::sin(phase) * 0.45 + white * 0.55) * std::exp(-t * 22.0));
        } else if (flavor == 2u) {
            pcm[i] = static_cast<float>(white * std::exp(-t * 65.0) * 0.65);
        } else {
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
    HydrationContext& ctx) {
    if (ctx.storage != nullptr && !samplePath.empty()) {
        if (auto safePath = ctx.sdPolicy.validateRead(samplePath)) {
            if (auto bytes = ctx.storage->readBinaryFile(*safePath)) {
                if (auto wav = media::decodeWavBytes(*bytes)) {
                    auto aid = core::media::AssetId::create(ctx.nextAssetId++);
                    auto sr = core::SampleRate::create(wav->sampleRate);
                    auto total = core::SampleFrame::create(wav->monoSamples.size());
                    if (aid && sr && total) {
                        const core::media::SampleAssetMetadata meta{*aid, *sr, 1u, *total};
                        if (ctx.cache.registerBackingAsset(meta, wav->monoSamples).has_value()) {
                            ++ctx.wavLoaded;
                            return meta;
                        }
                    }
                }
            }
        }
    }
    auto aid = core::media::AssetId::create(ctx.nextAssetId++);
    auto pcm = synthesizeFallbackDrum(fallbackFlavor, ctx.sampleRate.value());
    auto total = core::SampleFrame::create(pcm.size());
    if (!aid || !total) return std::nullopt;
    const core::media::SampleAssetMetadata meta{*aid, ctx.sampleRate, 1u, *total};
    if (!ctx.cache.registerBackingAsset(meta, pcm).has_value()) return std::nullopt;
    ++ctx.fallbackLoaded;
    return meta;
}

std::uint16_t computeTrackStepMask16(const core::Track& track) noexcept {
    std::uint16_t mask = 0u;
    for (const auto& cd : track.clips()) {
        if (const auto* sc = std::get_if<core::SynthClip>(&cd)) {
            const std::uint64_t loopLen = std::max<std::uint64_t>(1u, sc->clip.loopLength().value());
            for (const auto& n : sc->clip.notes()) {
                const std::size_t col = static_cast<std::size_t>((n.onset().value() * 16u) / loopLen) & 15u;
                mask |= static_cast<std::uint16_t>(1u << col);
            }
        } else if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
            const std::uint64_t loopLen = std::max<std::uint64_t>(1u, kc->loopLength().value());
            for (const auto& r : kc->rows()) {
                for (const auto& n : r.notes()) {
                    const std::size_t col = static_cast<std::size_t>((n.onset().value() * 16u) / loopLen) & 15u;
                    mask |= static_cast<std::uint16_t>(1u << col);
                }
            }
        }
    }
    return mask;
}

std::expected<std::vector<audio::MultisampleZone>, ShellError> buildKitDrumZones(
    const core::Track& track, const persistence::ImportedPatchSummary& patch, HydrationContext& ctx) {
    std::vector<std::int32_t> kitPitches;
    for (const auto& cd : track.clips()) {
        if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
            for (const auto& row : kc->rows()) {
                const auto p = row.triggerPitch().value();
                if (std::find(kitPitches.begin(), kitPitches.end(), p) == kitPitches.end()) kitPitches.push_back(p);
            }
        }
    }
    if (kitPitches.empty()) kitPitches.push_back(36);
    std::vector<audio::MultisampleZone> zones;
    for (std::size_t r = 0; r < kitPitches.size(); ++r) {
        const std::string_view sp =
            (r < patch.drumSamplePaths.size()) ? std::string_view(patch.drumSamplePaths[r]) : std::string_view{};
        auto meta = registerWavOrFallback(sp, r, ctx);
        if (!meta) return std::unexpected(ShellError::InitFailed);
        audio::MultisampleZone z{};
        z.minPitch = kitPitches[r];
        z.maxPitch = kitPitches[r];
        z.rootPitch = kitPitches[r];
        z.asset = *meta;
        z.mode = audio::SamplePlayMode::Once;
        z.loopEnd = meta->totalFrames.value();
        z.gain = 0.9f;
        z.chokeGroup = (r < patch.drumChokeGroups.size()) ? patch.drumChokeGroups[r] : 0u;
        zones.push_back(z);
    }
    return zones;
}

std::expected<audio::SampleVoiceEngine, ShellError> buildSampleKitEngine(
    const core::Track& track,
    const persistence::ImportedPatchSummary& patch,
    std::size_t trackIndex,
    HydrationContext& ctx) {
    std::vector<audio::MultisampleZone> zones;
    if (track.kind() == core::TrackKind::Kit) {
        auto kitZones = buildKitDrumZones(track, patch, ctx);
        if (!kitZones) return std::unexpected(kitZones.error());
        zones = std::move(*kitZones);
    } else if (!patch.sampleZones.empty()) {
        std::int32_t prevTop = -1;
        for (std::size_t z = 0; z < patch.sampleZones.size(); ++z) {
            const auto& sz = patch.sampleZones[z];
            auto meta = registerWavOrFallback(sz.fileName, trackIndex + z, ctx);
            if (!meta) return std::unexpected(ShellError::InitFailed);
            const std::int32_t minP = std::clamp<std::int32_t>(prevTop + 1, 0, 127);
            const std::int32_t maxP = std::clamp<std::int32_t>(sz.rangeTopNote, minP, 127);
            const std::int32_t rootP = (minP + maxP) / 2;
            const auto playMode = patch.timeStretchEnable ? audio::SamplePlayMode::Stretch : audio::SamplePlayMode::Cut;
            audio::MultisampleZone zone{};
            zone.minPitch = minP;
            zone.maxPitch = maxP;
            zone.rootPitch = rootP;
            zone.asset = *meta;
            zone.mode = playMode;
            zone.loopEnd = meta->totalFrames.value();
            zone.gain = 0.85f;
            zone.sampleStart = sz.startSamplePos;
            zone.sampleEnd = sz.endSamplePos;
            zone.reversed = sz.reversed;
            zone.transposeSemi = sz.transpose;
            zones.push_back(zone);
            prevTop = maxP;
        }
    } else {
        auto meta = registerWavOrFallback(patch.samplePath, trackIndex, ctx);
        if (!meta) return std::unexpected(ShellError::InitFailed);
        audio::MultisampleZone zone{};
        zone.minPitch = 0;
        zone.maxPitch = 127;
        zone.rootPitch = 60;
        zone.asset = *meta;
        zone.mode = patch.timeStretchEnable ? audio::SamplePlayMode::Stretch : audio::SamplePlayMode::Cut;
        zone.loopEnd = meta->totalFrames.value();
        zone.gain = 0.85f;
        zone.reversed = patch.sampleReversed;
        zone.transposeSemi = patch.osc1Transpose;
        zones.push_back(zone);
    }
    auto sampEng = audio::SampleVoiceEngine::create(ctx.sampleRate, zones, 8, ctx.originFrame);
    if (!sampEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*sampEng);
}

std::expected<audio::OriginalFmVoiceEngine, ShellError> buildFmEngine(
    const persistence::ImportedPatchSummary& patch, const HydrationContext& ctx) {
    audio::OriginalFmPatchSpec fmSpec{};
    fmSpec.ampEnv.attackFrames = mapEnvFrames(patch.attack, 4u, 2048u, 16u);
    fmSpec.ampEnv.decayFrames = mapEnvFrames(patch.decay, 16u, 8192u, 64u);
    fmSpec.ampEnv.sustainLevel = mapSignedParam01(
        patch.sustain == 0 ? std::nullopt : std::optional<std::int32_t>(patch.sustain), 0.7f);
    fmSpec.ampEnv.releaseFrames = mapEnvFrames(patch.release, 16u, 4096u, 96u);
    auto fmPatch = audio::OriginalFmPatch::create(fmSpec);
    if (!fmPatch) return std::unexpected(ShellError::InitFailed);
    auto fmEng = audio::OriginalFmVoiceEngine::create(ctx.sampleRate, *fmPatch, 8, ctx.originFrame);
    if (!fmEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*fmEng);
}

std::expected<audio::WavetableVoiceEngine, ShellError> buildWavetableEngine(const HydrationContext& ctx) {
    auto wtAsset = audio::WavetableAsset::create(4, 64, ctx.builtInWt);
    auto wtPatch = audio::WavetablePatch::create(audio::WavetablePatchSpec{});
    if (!wtAsset || !wtPatch) return std::unexpected(ShellError::InitFailed);
    auto wtEng = audio::WavetableVoiceEngine::create(ctx.sampleRate, *wtAsset, *wtPatch, 8, ctx.originFrame);
    if (!wtEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*wtEng);
}

std::expected<audio::SubtractiveVoiceEngine, ShellError> buildSubtractiveEngine(
    const persistence::ImportedPatchSummary& patch, const HydrationContext& ctx) {
    audio::SubtractivePatchSpec subSpec{};
    subSpec.osc1.waveform = parseOscWaveform(patch.osc1Type, audio::Waveform::Saw);
    subSpec.osc1.transposeSemi = patch.osc1Transpose;
    subSpec.osc1.detuneCents = static_cast<float>(patch.osc1Cents);
    if (patch.oscAVolume) subSpec.osc1.level = mapSignedParam01(patch.oscAVolume, 1.0f);
    subSpec.osc2.waveform = parseOscWaveform(patch.osc2Type, audio::Waveform::Square);
    subSpec.osc2.transposeSemi = patch.osc2Transpose;
    subSpec.osc2.detuneCents = static_cast<float>(patch.osc2Cents);
    if (patch.oscBVolume) subSpec.osc2.level = mapSignedParam01(patch.oscBVolume, 0.5f);
    subSpec.osc2Sync = patch.osc2Sync;
    if (patch.noiseVolume) subSpec.noiseLevel = mapSignedParam01(patch.noiseVolume, 0.0f);
    subSpec.ampEnv.attackFrames = mapEnvFrames(patch.attack, 4u, 2048u, 16u);
    subSpec.ampEnv.decayFrames = mapEnvFrames(patch.decay, 16u, 8192u, 48u);
    subSpec.ampEnv.sustainLevel = mapSignedParam01(
        patch.sustain == 0 ? std::nullopt : std::optional<std::int32_t>(patch.sustain), 0.7f);
    subSpec.ampEnv.releaseFrames = mapEnvFrames(patch.release, 16u, 4096u, 64u);
    if (patch.env2Attack) subSpec.modEnv.attackFrames = mapEnvFrames(*patch.env2Attack, 4u, 2048u, 8u);
    if (patch.env2Decay) subSpec.modEnv.decayFrames = mapEnvFrames(*patch.env2Decay, 16u, 8192u, 64u);
    if (patch.env2Sustain) subSpec.modEnv.sustainLevel = mapSignedParam01(patch.env2Sustain, 0.2f);
    if (patch.env2Release) subSpec.modEnv.releaseFrames = mapEnvFrames(*patch.env2Release, 16u, 4096u, 32u);
    subSpec.cutoffNormalized = std::clamp(mapSignedParam01(patch.lpfFrequency, 0.72f), 0.08f, 0.98f);
    subSpec.resonanceNormalized = std::clamp(mapSignedParam01(patch.lpfResonance, 0.18f), 0.0f, 0.85f);
    if (patch.hpfFrequency) subSpec.hpfCutoffNormalized = std::clamp(mapSignedParam01(patch.hpfFrequency, 0.0f), 0.0f, 0.95f);
    if (patch.hpfResonance) subSpec.hpfResonanceNormalized = std::clamp(mapSignedParam01(patch.hpfResonance, 0.0f), 0.0f, 0.85f);
    if (toLowerAscii(patch.lpfMode).find("drive") != std::string::npos) subSpec.filterDrive = 0.45f;
    subSpec.unisonNum = std::clamp<std::uint8_t>(patch.unison.num, 1u, 8u);
    subSpec.unisonDetuneCents = std::clamp(static_cast<float>(patch.unison.detune), 0.0f, 50.0f);
    subSpec.unisonStereoSpread = std::clamp(static_cast<float>(patch.unison.stereoSpread) / 50.0f, 0.0f, 1.0f);
    if (patch.portamento) subSpec.portamentoSeconds = mapSignedParam01(patch.portamento, 0.0f) * 0.8f;
    if (toLowerAscii(patch.mode).find("ring") != std::string::npos) subSpec.ringModMix = 0.65f;

    subSpec.modRoutes[0] = {audio::ModSource::Env2, audio::ModDest::Cutoff, 0.30f};
    subSpec.modRoutes[1] = {audio::ModSource::Lfo1, audio::ModDest::Pan, 0.18f};
    subSpec.modRouteCount = 2;
    auto subPatch = audio::SubtractivePatch::create(subSpec);
    if (!subPatch) return std::unexpected(ShellError::InitFailed);
    auto subEng = audio::SubtractiveVoiceEngine::create(ctx.sampleRate, *subPatch, 8, ctx.originFrame);
    if (!subEng) return std::unexpected(ShellError::InitFailed);
    return std::move(*subEng);
}

std::vector<persistence::ImportedPatchSummary> ensureDefaultTrackPatches(
    const core::Project& project, std::vector<persistence::ImportedPatchSummary> trackPatches) {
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

core::ArpConfig parseHydratedArpConfig(const persistence::ImportedArpSummary& arp) {
    const std::string mode = toLowerAscii(arp.mode);
    if (mode == "up") return {core::ArpMode::Up, arp.numOctaves, 6u, 0.5f};
    if (mode == "down") return {core::ArpMode::Down, arp.numOctaves, 6u, 0.5f};
    if (mode == "both") return {core::ArpMode::Both, arp.numOctaves, 6u, 0.5f};
    if (mode == "random") return {core::ArpMode::Random, arp.numOctaves, 6u, 0.5f};
    return {};
}

std::expected<HydratedTrackSlot, ShellError> hydrateSingleTrack(
    const core::Track& tr,
    const persistence::ImportedPatchSummary& patch,
    std::size_t trackIndex,
    HydrationContext& ctx) {
    const std::string modeLower = toLowerAscii(patch.mode);
    const std::string osc1Lower = toLowerAscii(patch.osc1Type);
    const float defaultPan = (ctx.totalTracks <= 1u)
        ? 0.0f
        : -0.35f + 0.70f * (static_cast<float>(trackIndex) / static_cast<float>(ctx.totalTracks - 1u));
    const bool isExternalOnly = (tr.kind() == core::TrackKind::Midi || tr.kind() == core::TrackKind::Cv);
    const float gain = isExternalOnly
        ? 0.0f
        : (patch.volume
               ? std::clamp(ctx.busGainScale * (0.25f + 1.25f * mapSignedParam01(patch.volume, 0.75f)), 0.1f, 0.95f)
               : ctx.busGainScale);
    const float pan = patch.pan
        ? std::clamp(mapSignedParam01(patch.pan, 0.5f) * 2.0f - 1.0f, -0.95f, 0.95f)
        : defaultPan;
    const float cutoff01 = std::clamp(mapSignedParam01(patch.lpfFrequency, 0.72f), 0.08f, 0.98f);
    const float res01 = std::clamp(mapSignedParam01(patch.lpfResonance, 0.18f), 0.0f, 0.85f);

    HydratedTrackSlot slot{
        tr.id(), HydratedEngineKind::Subtractive,
        audio::SubtractiveVoiceEngine(*audio::SubtractiveVoiceEngine::create(
            ctx.sampleRate, *audio::SubtractivePatch::create(audio::SubtractivePatchSpec{}), 1, ctx.originFrame)),
        gain, pan, 0.15f, 0.20f,
        patch.sidechainSend ? mapSignedParam01(patch.sidechainSend, 0.0f) : 0.0f,
        cutoff01, res01,
        patch.hpfFrequency ? mapSignedParam01(patch.hpfFrequency, 0.0f) : 0.0f,
        patch.hpfResonance ? mapSignedParam01(patch.hpfResonance, 0.0f) : 0.0f,
        false, computeTrackStepMask16(tr), {}, {}, 0u, {}, {}, {}, {},
        patch.midiChannel.value_or(0u), patch.cvChannel.value_or(0u)};

    slot.arpeggiator.setConfig(parseHydratedArpConfig(patch.arpeggiator));

    if (tr.kind() == core::TrackKind::Kit || osc1Lower == "sample" || !patch.samplePath.empty() || !patch.sampleZones.empty()) {
        auto eng = buildSampleKitEngine(tr, patch, trackIndex, ctx);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::SampleKit;
        slot.engine.emplace<audio::SampleVoiceEngine>(std::move(*eng));
        slot.delaySend = 0.08f;
        slot.reverbSend = 0.12f;
    } else if (modeLower == "fm" || osc1Lower == "fm") {
        auto eng = buildFmEngine(patch, ctx);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Fm;
        slot.engine.emplace<audio::OriginalFmVoiceEngine>(std::move(*eng));
        slot.delaySend = 0.14f;
    } else if (osc1Lower == "wavetable") {
        auto eng = buildWavetableEngine(ctx);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Wavetable;
        slot.engine.emplace<audio::WavetableVoiceEngine>(std::move(*eng));
        slot.reverbSend = 0.22f;
    } else {
        auto eng = buildSubtractiveEngine(patch, ctx);
        if (!eng) return std::unexpected(eng.error());
        slot.kind = HydratedEngineKind::Subtractive;
        slot.engine.emplace<audio::SubtractiveVoiceEngine>(std::move(*eng));
    }

    if (patch.delayFeedback) slot.delaySend = std::clamp(mapSignedParam01(patch.delayFeedback, 0.15f) * 0.65f, 0.0f, 0.65f);
    if (patch.reverbAmount) slot.reverbSend = std::clamp(mapSignedParam01(patch.reverbAmount, 0.20f) * 0.70f, 0.0f, 0.70f);
    slot.affectEntire = patch.clipAffectEntire;
    slot.colourOffset = patch.clipColourOffset;
    if (!tr.clips().empty()) slot.loopLengthTicks = std::max<std::uint32_t>(1u, core::clipLoopLengthOf(tr.clips()[0]).value());
    slot.tickEvents.assign(64, ctx.dummyTick);
    slot.sampleEvents.assign(64, ctx.dummySample);
    return slot;
}

} // namespace

std::expected<HydratedTracksResult, ShellError> hydrateProjectTracks(
    const core::Project& project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    core::SampleRate sampleRate,
    const SdPathPolicy& sdPolicy,
    const PlatformStorageBackend* sampleStorage,
    media::ClusterSampleCache& sampleCache) {
    trackPatches = ensureDefaultTrackPatches(project, std::move(trackPatches));
    const auto originTick = *core::AbsoluteTick::create(0);
    const auto originFrame = *core::SampleFrame::create(0);
    const core::TimedEvent dummyTick{
        originTick, core::EventKind::Off,
        {*core::ActivationId::create(1), *core::NoteId::create(1), originTick},
        *core::Pitch::create(60), *core::Velocity::create(1)};
    const core::SampleEvent dummySample{
        originFrame, core::EventKind::Off, dummyTick.identity, dummyTick.pitch, dummyTick.velocity};
    const auto builtInWt = buildBuiltInWavetable();
    const std::size_t trackCount = std::max<std::size_t>(1u, project.tracks().size());
    const float busGainScale = std::clamp(1.1f / std::sqrt(static_cast<float>(trackCount)), 0.25f, 0.75f);

    HydrationContext ctx{
        sampleRate, originFrame, sdPolicy, sampleStorage, sampleCache,
        builtInWt, dummyTick, dummySample, busGainScale, project.tracks().size()};

    std::vector<HydratedTrackSlot> tracks;
    tracks.reserve(project.tracks().size());
    const persistence::ImportedPatchSummary emptyPatch{};
    for (std::size_t ti = 0; ti < project.tracks().size(); ++ti) {
        const auto& patch = (ti < trackPatches.size()) ? trackPatches[ti] : emptyPatch;
        auto slot = hydrateSingleTrack(project.tracks()[ti], patch, ti, ctx);
        if (!slot) return std::unexpected(slot.error());
        tracks.push_back(std::move(*slot));
    }

    return HydratedTracksResult{
        std::move(tracks), std::move(trackPatches), ctx.wavLoaded, ctx.fallbackLoaded};
}

} // namespace deluge::adapters::platform
