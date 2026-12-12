// SPDX-License-Identifier: GPL-3.0-or-later
#include "resample_recorder.hpp"
#include "platform_shell.hpp"
#include "wav_codec.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::adapters::platform {

StereoResampleRecorder::StereoResampleRecorder(std::size_t maxFrames, std::uint32_t sampleRate)
    : sampleRate_(sampleRate), bufL_(maxFrames, 0.0f), bufR_(maxFrames, 0.0f) {}

std::expected<StereoResampleRecorder, ResampleError> StereoResampleRecorder::create(
    std::size_t maxFrames, std::uint32_t sampleRate) {
    if (maxFrames == 0u || sampleRate < 8000u || sampleRate > 192000u) {
        return std::unexpected(ResampleError::InvalidCapacity);
    }
    return StereoResampleRecorder(maxFrames, sampleRate);
}

void StereoResampleRecorder::arm() noexcept {
    written_ = 0u;
    armed_ = true;
}

void StereoResampleRecorder::disarm() noexcept {
    armed_ = false;
}

void StereoResampleRecorder::captureBlock(audio::StereoBufferView src) noexcept {
    if (!armed_ || written_ >= bufL_.size()) return;
    const std::size_t avail = bufL_.size() - written_;
    const std::size_t count = std::min({avail, src.left.size(), src.right.size()});
    for (std::size_t i = 0; i < count; ++i) {
        bufL_[written_ + i] = std::isfinite(src.left[i]) ? std::clamp(src.left[i], -1.0f, 1.0f) : 0.0f;
        bufR_[written_ + i] = std::isfinite(src.right[i]) ? std::clamp(src.right[i], -1.0f, 1.0f) : 0.0f;
    }
    written_ += count;
    if (written_ >= bufL_.size()) armed_ = false;
}

void StereoResampleRecorder::overdubBlock(
    audio::StereoBufferView src, std::size_t startFrame, float overdubMix) noexcept {
    if (startFrame >= bufL_.size()) return;
    const float mix = std::isfinite(overdubMix) ? std::clamp(overdubMix, 0.0f, 1.0f) : 1.0f;
    const std::size_t avail = bufL_.size() - startFrame;
    const std::size_t count = std::min({avail, src.left.size(), src.right.size()});
    for (std::size_t i = 0; i < count; ++i) {
        const float inL = std::isfinite(src.left[i]) ? src.left[i] : 0.0f;
        const float inR = std::isfinite(src.right[i]) ? src.right[i] : 0.0f;
        bufL_[startFrame + i] = std::clamp(bufL_[startFrame + i] + inL * mix, -1.0f, 1.0f);
        bufR_[startFrame + i] = std::clamp(bufR_[startFrame + i] + inR * mix, -1.0f, 1.0f);
    }
    written_ = std::max(written_, startFrame + count);
}

std::expected<std::string, ResampleError> StereoResampleRecorder::flushToSandboxedWav(
    std::string_view fileName, const SdPathPolicy& policy, PlatformStorageBackend& storage) const {
    if (written_ == 0u || fileName.empty()) return std::unexpected(ResampleError::NothingRecorded);
    auto wav = media::encodeStereoWav16(
        std::span<const float>{bufL_.data(), written_},
        std::span<const float>{bufR_.data(), written_},
        sampleRate_);
    if (!wav) return std::unexpected(ResampleError::EncodeFailure);

    std::string requested = "/SAMPLES/RESAMPLE/";
    requested.append(fileName);
    auto safe = policy.redirectSavePath(requested);
    if (!safe) return std::unexpected(ResampleError::SdPolicyViolation);
    auto verified = policy.validateWrite(*safe);
    if (!verified) return std::unexpected(ResampleError::SdPolicyViolation);
    if (!storage.writeBinaryFile(*verified, *wav)) {
        return std::unexpected(ResampleError::StorageFailure);
    }
    return *verified;
}

} // namespace deluge::adapters::platform
