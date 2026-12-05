// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include "sample_clock.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace deluge::core::media {

struct AssetIdTag;
using AssetId = CheckedValue<AssetIdTag, std::uint64_t, 1, UINT64_MAX>;

enum class MediaError {
    InvalidMetadata,
    TrimOutOfBounds,
    AssetNotLoaded,
    ReadOutOfBounds,
    NotRecording,
    AlreadyRecording,
    CapacityExceeded
};

// Immutable sample asset identity & metadata (separate from filesystem paths and cached clusters).
struct SampleAssetMetadata final {
    AssetId id;
    SampleRate sampleRate;
    std::uint8_t channels; // 1 (mono) or 2 (stereo)
    SampleFrame totalFrames;
    bool operator==(const SampleAssetMetadata&) const = default;
};

// Authored AudioClip region referencing an immutable AssetId without owning sample buffers.
class AudioClipRegion final {
public:
    static std::expected<AudioClipRegion, MediaError> create(
        ClipId clipId,
        const SampleAssetMetadata& asset,
        SampleFrame trimStart,
        SampleFrame trimLength,
        bool looping,
        bool timeStretch) {
        if (asset.channels != 1U && asset.channels != 2U) {
            return std::unexpected(MediaError::InvalidMetadata);
        }
        if (trimLength.value() == 0U ||
            trimStart.value() > asset.totalFrames.value() ||
            trimLength.value() > asset.totalFrames.value() - trimStart.value()) {
            return std::unexpected(MediaError::TrimOutOfBounds);
        }
        return AudioClipRegion(clipId, asset.id, trimStart, trimLength, looping, timeStretch);
    }

    ClipId clipId() const noexcept { return clipId_; }
    AssetId assetId() const noexcept { return assetId_; }
    SampleFrame trimStart() const noexcept { return trimStart_; }
    SampleFrame trimLength() const noexcept { return trimLength_; }
    bool looping() const noexcept { return looping_; }
    bool timeStretch() const noexcept { return timeStretch_; }
    bool operator==(const AudioClipRegion&) const = default;

private:
    AudioClipRegion(ClipId clipId, AssetId assetId, SampleFrame trimStart,
                    SampleFrame trimLength, bool looping, bool timeStretch) noexcept
        : clipId_(clipId), assetId_(assetId), trimStart_(trimStart),
          trimLength_(trimLength), looping_(looping), timeStretch_(timeStretch) {}

    ClipId clipId_;
    AssetId assetId_;
    SampleFrame trimStart_;
    SampleFrame trimLength_;
    bool looping_;
    bool timeStretch_;
};

// Pure media-cache read boundary (implemented by host/SD/DMA cache adapters, never in src/core).
class SampleFrameReader {
public:
    virtual ~SampleFrameReader() = default;
    virtual std::expected<std::size_t, MediaError> readMonoFrames(
        AssetId assetId,
        SampleFrame startFrame,
        std::span<float> dst) const = 0;
};

// Pure audio recording sink boundary separating active capture from authored AudioClipRegion commit.
class AudioCaptureSink {
public:
    virtual ~AudioCaptureSink() = default;
    virtual std::expected<void, MediaError> beginCapture(AssetId targetAsset, SampleRate rate) = 0;
    virtual std::expected<std::size_t, MediaError> appendMonoFrames(std::span<const float> src) = 0;
    virtual std::expected<SampleAssetMetadata, MediaError> finishCapture() = 0;
};

} // namespace deluge::core::media
