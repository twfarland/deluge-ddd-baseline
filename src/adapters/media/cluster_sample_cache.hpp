// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "media_boundary.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace deluge::adapters::media {

// Fixed-capacity LRU cluster sample cache implementing core::media::SampleFrameReader.
// Simulates Deluge's bounded SDRAM cluster residency over backing assets without filesystem/SD globals.
// Non-RT setup (`create`, `registerBackingAsset`) allocates; steady-state `readMonoFrames`
// performs 0 dynamic heap allocations.
class ClusterSampleCache final : public core::media::SampleFrameReader {
public:
    static std::expected<ClusterSampleCache, core::media::MediaError> create(
        std::size_t clusterSizeFrames,
        std::size_t maxResidentClusters);

    // Non-RT setup: registers a backing sample store (analogous to an indexed SD file).
    std::expected<void, core::media::MediaError> registerBackingAsset(
        const core::media::SampleAssetMetadata& meta,
        std::span<const float> monoSamples);

    // Steady-state RT read: 0 dynamic heap allocations.
    std::expected<std::size_t, core::media::MediaError> readMonoFrames(
        core::media::AssetId assetId,
        core::SampleFrame startFrame,
        std::span<float> dst) const override;

    std::size_t clusterSizeFrames() const noexcept { return clusterSizeFrames_; }
    std::size_t maxResidentClusters() const noexcept { return slots_.size(); }
    std::size_t residentClusterCount() const noexcept;
    std::uint64_t cacheHits() const noexcept { return hits_; }
    std::uint64_t cacheMisses() const noexcept { return misses_; }
    std::uint64_t evictions() const noexcept { return evictions_; }
    void resetCache() noexcept;

private:
    struct BackingAsset final {
        core::media::SampleAssetMetadata meta;
        std::vector<float> samples;
    };

    struct ClusterSlot final {
        bool valid{false};
        std::uint64_t assetId{0};
        std::uint64_t clusterIndex{0};
        std::uint64_t lastUsedTick{0};
        std::size_t validFrames{0};
        std::vector<float> frames;
    };

    ClusterSampleCache(std::size_t clusterSizeFrames, std::size_t maxResidentClusters);
    const BackingAsset* findBacking(core::media::AssetId id) const noexcept;
    const ClusterSlot& loadOrFetchCluster(
        const BackingAsset& asset, std::uint64_t clusterIndex) const noexcept;

    std::size_t clusterSizeFrames_;
    std::vector<BackingAsset> backingAssets_;
    mutable std::vector<ClusterSlot> slots_;
    mutable std::uint64_t lruClock_{0};
    mutable std::uint64_t hits_{0};
    mutable std::uint64_t misses_{0};
    mutable std::uint64_t evictions_{0};
};

// Fixed-capacity mono capture/resampling buffer implementing core::media::AudioCaptureSink.
// Pre-allocates `maxFrames` in `create()`; steady-state `appendMonoFrames` performs 0 allocations.
class BoundedAudioCaptureBuffer final : public core::media::AudioCaptureSink {
public:
    static std::expected<BoundedAudioCaptureBuffer, core::media::MediaError> create(
        std::size_t maxFrames);

    std::expected<void, core::media::MediaError> beginCapture(
        core::media::AssetId targetAsset, core::SampleRate rate) override;

    std::expected<std::size_t, core::media::MediaError> appendMonoFrames(
        std::span<const float> src) override;

    std::expected<core::media::SampleAssetMetadata, core::media::MediaError> finishCapture() override;

    bool capturing() const noexcept { return capturing_; }
    std::size_t capturedFrames() const noexcept { return written_; }
    std::size_t maxFrames() const noexcept { return buffer_.size(); }
    std::span<const float> capturedSpan() const & noexcept {
        return std::span<const float>{buffer_.data(), written_};
    }
    std::span<const float> capturedSpan() const && = delete;

private:
    explicit BoundedAudioCaptureBuffer(std::size_t maxFrames);

    std::vector<float> buffer_;
    bool capturing_{false};
    core::media::AssetId targetAsset_{*core::media::AssetId::create(1)};
    core::SampleRate rate_{*core::SampleRate::create(44100)};
    std::size_t written_{0};
};

} // namespace deluge::adapters::media
