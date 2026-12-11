// SPDX-License-Identifier: GPL-3.0-or-later
#include "sample_looper_engine.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::audio {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;

bool validZone(const MultisampleZone& z) noexcept {
    if (z.minPitch > z.maxPitch || z.asset.channels != 1u || z.asset.totalFrames.value() == 0u) {
        return false;
    }
    const std::uint64_t end = (z.loopEnd == 0u) ? z.asset.totalFrames.value() : z.loopEnd;
    if (z.loopStart >= end || end > z.asset.totalFrames.value()) return false;
    if (!std::isfinite(z.stretchRatio) || z.stretchRatio < 0.25f || z.stretchRatio > 4.0f) return false;
    if (!std::isfinite(z.gain) || z.gain < 0.0f || z.gain > 2.0f) return false;
    if (!std::isfinite(z.pan) || z.pan < -1.0f || z.pan > 1.0f) return false;
    return static_cast<std::uint8_t>(z.mode) <= static_cast<std::uint8_t>(SamplePlayMode::Stretch);
}

} // namespace

SampleVoiceEngine::SampleVoiceEngine(
    core::SampleRate sr, std::vector<MultisampleZone> zones,
    std::size_t maxVoices, core::SampleFrame origin)
    : sampleRate_(sr), zones_(std::move(zones)), cursor_(origin),
      voices_(maxVoices), backupVoices_(maxVoices) {
    for (std::size_t i = 0; i < kOlaGrainSize; ++i) {
        hannWindow_[i] = static_cast<float>(
            0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(kOlaGrainSize))));
    }
}

std::expected<SampleVoiceEngine, SampleEngineError> SampleVoiceEngine::create(
    core::SampleRate sampleRate,
    std::span<const MultisampleZone> zones,
    std::size_t maxVoices,
    core::SampleFrame origin) {
    if (sampleRate.value() == 0u) return std::unexpected(SampleEngineError::InvalidSampleRate);
    if (maxVoices == 0u) return std::unexpected(SampleEngineError::InvalidCapacity);
    if (zones.empty()) return std::unexpected(SampleEngineError::InvalidZone);
    for (const auto& z : zones) {
        if (!validZone(z)) return std::unexpected(SampleEngineError::InvalidZone);
    }
    return SampleVoiceEngine(
        sampleRate, std::vector<MultisampleZone>(zones.begin(), zones.end()), maxVoices, origin);
}

void SampleVoiceEngine::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    for (auto& v : voices_) v = VoiceSlot{};
}

std::size_t SampleVoiceEngine::activeVoiceCount() const noexcept {
    std::size_t count = 0;
    for (const auto& v : voices_) if (v.active) ++count;
    return count;
}

float SampleVoiceEngine::readLinear(
    const core::media::SampleFrameReader& reader,
    const MultisampleZone& zone,
    double pos) noexcept {
    const std::uint64_t total = zone.asset.totalFrames.value();
    if (pos < 0.0 || pos >= static_cast<double>(total)) return 0.0f;
    const std::uint64_t idx = static_cast<std::uint64_t>(pos);
    const float frac = static_cast<float>(pos - static_cast<double>(idx));
    std::array<float, 2> pair{0.0f, 0.0f};
    auto f = core::SampleFrame::create(idx);
    if (!f) return 0.0f;
    auto got = reader.readMonoFrames(zone.asset.id, *f, pair);
    if (!got || *got == 0u) return 0.0f;
    if (*got == 1u) return pair[0];
    return pair[0] + (pair[1] - pair[0]) * frac;
}

std::expected<void, EngineError> SampleVoiceEngine::applyEvent(const core::SampleEvent& ev, double sr) noexcept {
    if (ev.kind == core::EventKind::On) {
        std::size_t zoneIdx = zones_.size();
        for (std::size_t z = 0; z < zones_.size(); ++z) {
            if (ev.pitch.value() >= zones_[z].minPitch && ev.pitch.value() <= zones_[z].maxPitch) {
                zoneIdx = z;
                break;
            }
        }
        if (zoneIdx == zones_.size()) return {}; // unmapped pitch skipped cleanly

        const auto& zone = zones_[zoneIdx];
        // Official 4.1.4 Kit choke groups: triggering a non-zero chokeGroup silences active peers in that group.
        if (zone.chokeGroup != 0u) {
            for (auto& existing : voices_) {
                if (existing.active && zones_[existing.zoneIndex].chokeGroup == zone.chokeGroup) {
                    existing.active = false;
                }
            }
        }
        std::size_t freeIdx = voices_.size();
        for (std::size_t i = 0; i < voices_.size(); ++i) {
            if (voices_[i].active && voices_[i].identity == ev.identity) {
                return std::unexpected(EngineError::DuplicateVoiceIdentity);
            }
            if (!voices_[i].active && freeIdx == voices_.size()) freeIdx = i;
        }
        if (freeIdx == voices_.size()) return std::unexpected(EngineError::VoiceCapacityExceeded);

        auto& v = voices_[freeIdx];
        v = VoiceSlot{};
        v.active = true;
        v.zoneIndex = zoneIdx;
        v.identity = ev.identity;
        v.pitch = ev.pitch;
        v.velocityNorm = static_cast<float>(ev.velocity.value()) / 127.0f;
        const double rateScale = static_cast<double>(zone.asset.sampleRate.value()) / sr;
        const double semiDiff = static_cast<double>(ev.pitch.value() - zone.rootPitch + zone.transposeSemi);
        v.pitchStep = rateScale * std::exp2(semiDiff / 12.0);
        const std::uint64_t total = zone.asset.totalFrames.value();
        const std::uint64_t sStart = std::min(zone.sampleStart, total > 0u ? total - 1u : 0u);
        const std::uint64_t sEnd = (zone.sampleEnd == 0u || zone.sampleEnd > total) ? total : zone.sampleEnd;
        v.readPos = zone.reversed
            ? static_cast<double>(sEnd > 0u ? sEnd - 1u : 0u)
            : static_cast<double>(sStart);
        v.stretchAnchor = static_cast<double>(sStart);
        v.grainPosA = static_cast<double>(sStart);
        v.grainPosB = static_cast<double>(sStart);
        v.grainPhaseB = kOlaHopSize;
        return {};
    }

    for (auto& v : voices_) {
        if (v.active && v.identity == ev.identity) {
            if (zones_[v.zoneIndex].mode == SamplePlayMode::Once) return {};
            if (v.releasing) return std::unexpected(EngineError::DuplicateVoiceOff);
            v.releasing = true;
            return {};
        }
    }
    return {}; // one-shot voice may already have finished naturally
}

void SampleVoiceEngine::stepVoiceSample(
    VoiceSlot& v, const core::media::SampleFrameReader& reader,
    float& mixL, float& mixR) noexcept {
    const auto& zone = zones_[v.zoneIndex];
    const std::uint64_t total = zone.asset.totalFrames.value();
    const std::uint64_t sStart = std::min(zone.sampleStart, total > 0u ? total - 1u : 0u);
    const std::uint64_t sEnd = (zone.sampleEnd == 0u || zone.sampleEnd > total) ? total : zone.sampleEnd;
    const std::uint64_t loopStart = std::max(zone.loopStart, sStart);
    const std::uint64_t loopEnd = (zone.loopEnd == 0u) ? sEnd : std::min(zone.loopEnd, sEnd);

    float sample = 0.0f;
    if (zone.mode == SamplePlayMode::Stretch) {
        const float sA = readLinear(reader, zone, v.grainPosA) * hannWindow_[v.grainPhaseA];
        const float sB = readLinear(reader, zone, v.grainPosB) * hannWindow_[v.grainPhaseB];
        sample = sA + sB;
        v.grainPosA += v.pitchStep;
        v.grainPosB += v.pitchStep;
        v.stretchAnchor += static_cast<double>(zone.stretchRatio);
        if (++v.grainPhaseA >= kOlaGrainSize) { v.grainPhaseA = 0; v.grainPosA = v.stretchAnchor; }
        if (++v.grainPhaseB >= kOlaGrainSize) { v.grainPhaseB = 0; v.grainPosB = v.stretchAnchor; }
        if (v.stretchAnchor >= static_cast<double>(sEnd)) v.active = false;
    } else if (zone.reversed) {
        sample = readLinear(reader, zone, v.readPos);
        v.readPos -= v.pitchStep;
        if (v.readPos < static_cast<double>(sStart)) {
            if (zone.mode == SamplePlayMode::Loop && !v.releasing && sEnd > sStart) {
                v.readPos = static_cast<double>(sEnd - 1u);
            } else {
                v.active = false;
            }
        }
    } else {
        sample = readLinear(reader, zone, v.readPos);
        v.readPos += v.pitchStep;
        if (zone.mode == SamplePlayMode::Loop && !v.releasing && loopEnd > loopStart) {
            if (v.readPos >= static_cast<double>(loopEnd)) {
                const double loopSpan = static_cast<double>(loopEnd - loopStart);
                v.readPos = static_cast<double>(loopStart) +
                            std::fmod(v.readPos - static_cast<double>(loopStart), loopSpan);
            }
        } else if (v.readPos >= static_cast<double>(sEnd)) {
            v.active = false;
        }
    }

    if (v.releasing) {
        v.releaseGain -= 1.0f / 32.0f;
        if (v.releaseGain <= 0.0f) { v.releaseGain = 0.0f; v.active = false; }
    }

    const float out = sample * v.velocityNorm * zone.gain * v.releaseGain;
    mixL += out * std::sqrt(0.5f * (1.0f - zone.pan));
    mixR += out * std::sqrt(0.5f * (1.0f + zone.pan));
}

std::expected<RenderBlockResult, EngineError> SampleVoiceEngine::renderStereoBlock(
    core::SampleFrame begin,
    core::SampleFrame end,
    std::span<const core::SampleEvent> events,
    const core::media::SampleFrameReader& reader,
    StereoBufferView stereoOut) {
    if (end.value() < begin.value()) return std::unexpected(EngineError::InvalidRange);
    if (begin != cursor_) return std::unexpected(EngineError::NonContiguousBegin);
    const std::uint64_t frameCount64 = end.value() - begin.value();
    if (!std::in_range<std::size_t>(frameCount64)) return std::unexpected(EngineError::BufferTooSmall);
    const std::size_t frameCount = static_cast<std::size_t>(frameCount64);
    if (stereoOut.left.size() < frameCount || stereoOut.right.size() < frameCount) {
        return std::unexpected(EngineError::BufferTooSmall);
    }
    std::uint64_t prevFrame = begin.value();
    for (const auto& ev : events) {
        const auto f = ev.frame.value();
        if (f < begin.value() || f >= end.value()) return std::unexpected(EngineError::EventOutOfRange);
        if (f < prevFrame) return std::unexpected(EngineError::UnorderedEvents);
        prevFrame = f;
    }
    if (frameCount == 0u) return RenderBlockResult{0u, activeVoiceCount()};

    for (std::size_t i = 0; i < voices_.size(); ++i) backupVoices_[i] = voices_[i];
    const auto restore = [&]() noexcept {
        for (std::size_t i = 0; i < voices_.size(); ++i) voices_[i] = backupVoices_[i];
    };

    const double sr = static_cast<double>(sampleRate_.value());
    std::size_t evIdx = 0;

    for (std::size_t s = 0; s < frameCount; ++s) {
        const std::uint64_t curFrame = begin.value() + s;
        while (evIdx < events.size() && events[evIdx].frame.value() == curFrame) {
            if (auto res = applyEvent(events[evIdx++], sr); !res) {
                restore();
                return std::unexpected(res.error());
            }
        }
        float mixL = 0.0f;
        float mixR = 0.0f;
        for (auto& v : voices_) {
            if (v.active) stepVoiceSample(v, reader, mixL, mixR);
        }
        stereoOut.left[s] = std::clamp(mixL, -1.0f, 1.0f);
        stereoOut.right[s] = std::clamp(mixR, -1.0f, 1.0f);
    }

    cursor_ = end;
    return RenderBlockResult{frameCount, activeVoiceCount()};
}

// --- AudioClipLooper ---

AudioClipLooper::AudioClipLooper(
    core::media::AudioClipRegion region, float stretchRatio,
    float gain, float pan, core::SampleFrame origin) noexcept
    : region_(region), stretchRatio_(stretchRatio), gain_(gain), pan_(pan), cursor_(origin) {}

std::expected<AudioClipLooper, SampleEngineError> AudioClipLooper::create(
    core::media::AudioClipRegion region,
    float stretchRatio,
    float gain,
    float pan,
    core::SampleFrame origin) {
    if (!std::isfinite(stretchRatio) || stretchRatio < 0.25f || stretchRatio > 4.0f ||
        !std::isfinite(gain) || gain < 0.0f || gain > 2.0f ||
        !std::isfinite(pan) || pan < -1.0f || pan > 1.0f) {
        return std::unexpected(SampleEngineError::InvalidZone);
    }
    return AudioClipLooper(region, stretchRatio, gain, pan, origin);
}

void AudioClipLooper::reset(core::SampleFrame origin) noexcept {
    cursor_ = origin;
    playPos_ = 0.0;
    finished_ = false;
}

std::expected<std::size_t, core::media::MediaError> AudioClipLooper::renderStereoBlock(
    core::SampleFrame begin,
    core::SampleFrame end,
    const core::media::SampleFrameReader& reader,
    StereoBufferView stereoOut) noexcept {
    if (end.value() < begin.value() || begin != cursor_) {
        return std::unexpected(core::media::MediaError::ReadOutOfBounds);
    }
    const std::size_t frameCount = static_cast<std::size_t>(end.value() - begin.value());
    if (stereoOut.left.size() < frameCount || stereoOut.right.size() < frameCount) {
        return std::unexpected(core::media::MediaError::CapacityExceeded);
    }

    const double trimLen = static_cast<double>(region_.trimLength().value());
    const std::uint64_t trimStart = region_.trimStart().value();
    const double step = region_.timeStretch() ? static_cast<double>(stretchRatio_) : 1.0;
    const float gainL = std::sqrt(0.5f * (1.0f - pan_)) * gain_;
    const float gainR = std::sqrt(0.5f * (1.0f + pan_)) * gain_;

    for (std::size_t i = 0; i < frameCount; ++i) {
        if (finished_) {
            stereoOut.left[i] = 0.0f;
            stereoOut.right[i] = 0.0f;
            continue;
        }
        const std::uint64_t relIdx = static_cast<std::uint64_t>(playPos_);
        const float frac = static_cast<float>(playPos_ - static_cast<double>(relIdx));
        std::array<float, 2> pair{0.0f, 0.0f};
        auto framePos = core::SampleFrame::create(trimStart + relIdx);
        float sample = 0.0f;
        if (framePos) {
            auto got = reader.readMonoFrames(region_.assetId(), *framePos, pair);
            if (!got) return std::unexpected(got.error());
            if (*got == 1u) sample = pair[0];
            else if (*got >= 2u) sample = pair[0] + (pair[1] - pair[0]) * frac;
        }
        stereoOut.left[i] = std::clamp(sample * gainL, -1.0f, 1.0f);
        stereoOut.right[i] = std::clamp(sample * gainR, -1.0f, 1.0f);

        playPos_ += step;
        if (playPos_ >= trimLen) {
            if (region_.looping()) {
                playPos_ = std::fmod(playPos_, trimLen);
            } else {
                finished_ = true;
            }
        }
    }

    cursor_ = end;
    return frameCount;
}

std::vector<MultisampleZone> sliceSampleEqually(
    const core::media::SampleAssetMetadata& asset,
    std::size_t numSlices,
    std::int32_t basePitch,
    SamplePlayMode mode) {
    std::vector<MultisampleZone> out;
    const std::uint64_t total = asset.totalFrames.value();
    if (numSlices == 0u || total == 0u) return out;
    const std::size_t capped = std::min<std::size_t>(numSlices, 32u);
    const std::uint64_t sliceLen = std::max<std::uint64_t>(1u, total / static_cast<std::uint64_t>(capped));
    out.reserve(capped);
    for (std::size_t i = 0; i < capped; ++i) {
        const std::uint64_t sStart = static_cast<std::uint64_t>(i) * sliceLen;
        if (sStart >= total) break;
        const std::uint64_t sEnd = (i + 1u == capped) ? total : std::min<std::uint64_t>(total, sStart + sliceLen);
        const std::int32_t pitch = std::clamp<std::int32_t>(basePitch + static_cast<std::int32_t>(i), 0, 127);
        MultisampleZone z{};
        z.minPitch = pitch;
        z.maxPitch = pitch;
        z.rootPitch = pitch;
        z.asset = asset;
        z.mode = mode;
        z.sampleStart = sStart;
        z.sampleEnd = sEnd;
        out.push_back(z);
    }
    return out;
}

} // namespace deluge::audio
