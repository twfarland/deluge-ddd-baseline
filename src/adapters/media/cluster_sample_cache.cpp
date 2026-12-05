// SPDX-License-Identifier: GPL-3.0-or-later
#include "cluster_sample_cache.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::adapters::media {

ClusterSampleCache::ClusterSampleCache(
    std::size_t clusterSizeFrames, std::size_t maxResidentClusters)
    : clusterSizeFrames_(clusterSizeFrames), slots_(maxResidentClusters) {
    for (auto& s : slots_) {
        s.frames.assign(clusterSizeFrames, 0.0f);
    }
}

std::expected<ClusterSampleCache, core::media::MediaError> ClusterSampleCache::create(
    std::size_t clusterSizeFrames, std::size_t maxResidentClusters) {
    if (clusterSizeFrames == 0u || maxResidentClusters == 0u) {
        return std::unexpected(core::media::MediaError::InvalidMetadata);
    }
    return ClusterSampleCache(clusterSizeFrames, maxResidentClusters);
}

std::expected<void, core::media::MediaError> ClusterSampleCache::registerBackingAsset(
    const core::media::SampleAssetMetadata& meta,
    std::span<const float> monoSamples) {
    if (meta.channels != 1u || meta.totalFrames.value() != monoSamples.size() ||
        monoSamples.empty()) {
        return std::unexpected(core::media::MediaError::InvalidMetadata);
    }
    for (float s : monoSamples) {
        if (!std::isfinite(s)) return std::unexpected(core::media::MediaError::InvalidMetadata);
    }
    for (auto& existing : backingAssets_) {
        if (existing.meta.id == meta.id) {
            existing.meta = meta;
            existing.samples.assign(monoSamples.begin(), monoSamples.end());
            resetCache();
            return {};
        }
    }
    backingAssets_.push_back(BackingAsset{meta, std::vector<float>(monoSamples.begin(), monoSamples.end())});
    return {};
}

const ClusterSampleCache::BackingAsset* ClusterSampleCache::findBacking(
    core::media::AssetId id) const noexcept {
    for (const auto& a : backingAssets_) {
        if (a.meta.id == id) return &a;
    }
    return nullptr;
}

const ClusterSampleCache::ClusterSlot& ClusterSampleCache::loadOrFetchCluster(
    const BackingAsset& asset, std::uint64_t clusterIndex) const noexcept {
    const std::uint64_t aid = asset.meta.id.value();
    for (auto& slot : slots_) {
        if (slot.valid && slot.assetId == aid && slot.clusterIndex == clusterIndex) {
            ++hits_;
            slot.lastUsedTick = ++lruClock_;
            return slot;
        }
    }

    ++misses_;
    std::size_t victim = 0;
    bool foundInvalid = false;
    std::uint64_t oldestTick = UINT64_MAX;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (!slots_[i].valid) {
            victim = i;
            foundInvalid = true;
            break;
        }
        if (slots_[i].lastUsedTick < oldestTick) {
            oldestTick = slots_[i].lastUsedTick;
            victim = i;
        }
    }
    if (!foundInvalid) {
        ++evictions_;
    }

    auto& dst = slots_[victim];
    dst.valid = true;
    dst.assetId = aid;
    dst.clusterIndex = clusterIndex;
    dst.lastUsedTick = ++lruClock_;

    const std::size_t startIdx = static_cast<std::size_t>(clusterIndex) * clusterSizeFrames_;
    const std::size_t avail = (startIdx < asset.samples.size()) ? (asset.samples.size() - startIdx) : 0u;
    dst.validFrames = std::min(clusterSizeFrames_, avail);
    std::copy_n(asset.samples.data() + startIdx, dst.validFrames, dst.frames.data());
    if (dst.validFrames < clusterSizeFrames_) {
        std::fill(dst.frames.begin() + static_cast<std::ptrdiff_t>(dst.validFrames), dst.frames.end(), 0.0f);
    }
    return dst;
}

std::expected<std::size_t, core::media::MediaError> ClusterSampleCache::readMonoFrames(
    core::media::AssetId assetId,
    core::SampleFrame startFrame,
    std::span<float> dst) const {
    const auto* asset = findBacking(assetId);
    if (!asset) return std::unexpected(core::media::MediaError::AssetNotLoaded);
    if (startFrame.value() > asset->meta.totalFrames.value()) {
        return std::unexpected(core::media::MediaError::ReadOutOfBounds);
    }
    if (dst.empty() || startFrame.value() == asset->meta.totalFrames.value()) {
        return static_cast<std::size_t>(0);
    }

    const std::size_t remainingInAsset =
        static_cast<std::size_t>(asset->meta.totalFrames.value() - startFrame.value());
    const std::size_t toRead = std::min(dst.size(), remainingInAsset);

    std::size_t copied = 0;
    std::uint64_t pos = startFrame.value();
    while (copied < toRead) {
        const std::uint64_t clusterIdx = pos / clusterSizeFrames_;
        const std::size_t offsetInCluster = static_cast<std::size_t>(pos % clusterSizeFrames_);
        const auto& slot = loadOrFetchCluster(*asset, clusterIdx);
        const std::size_t availInSlot =
            (offsetInCluster < slot.validFrames) ? (slot.validFrames - offsetInCluster) : 0u;
        const std::size_t chunk = std::min(toRead - copied, availInSlot);
        if (chunk == 0u) break;
        std::copy_n(slot.frames.data() + offsetInCluster, chunk, dst.data() + copied);
        copied += chunk;
        pos += chunk;
    }
    return copied;
}

std::size_t ClusterSampleCache::residentClusterCount() const noexcept {
    std::size_t count = 0;
    for (const auto& s : slots_) if (s.valid) ++count;
    return count;
}

void ClusterSampleCache::resetCache() noexcept {
    for (auto& s : slots_) {
        s.valid = false;
        s.validFrames = 0;
        s.lastUsedTick = 0;
    }
    lruClock_ = 0;
    hits_ = 0;
    misses_ = 0;
    evictions_ = 0;
}

// --- BoundedAudioCaptureBuffer ---

BoundedAudioCaptureBuffer::BoundedAudioCaptureBuffer(std::size_t maxFrames)
    : buffer_(maxFrames, 0.0f) {}

std::expected<BoundedAudioCaptureBuffer, core::media::MediaError>
BoundedAudioCaptureBuffer::create(std::size_t maxFrames) {
    if (maxFrames == 0u) return std::unexpected(core::media::MediaError::CapacityExceeded);
    return BoundedAudioCaptureBuffer(maxFrames);
}

std::expected<void, core::media::MediaError> BoundedAudioCaptureBuffer::beginCapture(
    core::media::AssetId targetAsset, core::SampleRate rate) {
    if (capturing_) return std::unexpected(core::media::MediaError::AlreadyRecording);
    targetAsset_ = targetAsset;
    rate_ = rate;
    written_ = 0;
    capturing_ = true;
    return {};
}

std::expected<std::size_t, core::media::MediaError> BoundedAudioCaptureBuffer::appendMonoFrames(
    std::span<const float> src) {
    if (!capturing_) return std::unexpected(core::media::MediaError::NotRecording);
    if (src.size() > buffer_.size() - written_) {
        return std::unexpected(core::media::MediaError::CapacityExceeded);
    }
    std::copy(src.begin(), src.end(), buffer_.begin() + static_cast<std::ptrdiff_t>(written_));
    written_ += src.size();
    return src.size();
}

std::expected<core::media::SampleAssetMetadata, core::media::MediaError>
BoundedAudioCaptureBuffer::finishCapture() {
    if (!capturing_) return std::unexpected(core::media::MediaError::NotRecording);
    capturing_ = false;
    auto total = core::SampleFrame::create(written_);
    if (!total) return std::unexpected(core::media::MediaError::InvalidMetadata);
    return core::media::SampleAssetMetadata{targetAsset_, rate_, 1u, *total};
}

} // namespace deluge::adapters::media
