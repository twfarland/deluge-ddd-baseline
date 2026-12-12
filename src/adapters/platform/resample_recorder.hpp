// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sd_safety.hpp"
#include "subtractive_engine.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace deluge::adapters::platform {

class PlatformStorageBackend;

enum class ResampleError { InvalidCapacity, NothingRecorded, EncodeFailure, SdPolicyViolation, StorageFailure };

// Zero-allocation RT stereo capture buffer for Official 4.1.4 Resampling & Audio Clip recording.
// Audio ISR calls `captureBlock` (0 heap allocs); non-RT main loop flushes 16-bit WAV strictly
// inside `/DELUGE_DDD/SAMPLES/RESAMPLE/...` via `SdPathPolicy`.
class StereoResampleRecorder final {
public:
    static std::expected<StereoResampleRecorder, ResampleError> create(
        std::size_t maxFrames, std::uint32_t sampleRate = 44100u);

    // Steady-state RT calls (0 heap allocations):
    void arm() noexcept;
    void disarm() noexcept;
    void captureBlock(audio::StereoBufferView src) noexcept;
    void overdubBlock(audio::StereoBufferView src, std::size_t startFrame, float overdubMix = 1.0f) noexcept;

    [[nodiscard]] bool armed() const noexcept { return armed_; }
    [[nodiscard]] std::size_t recordedFrames() const noexcept { return written_; }
    [[nodiscard]] std::size_t capacityFrames() const noexcept { return bufL_.size(); }
    [[nodiscard]] std::span<const float> recordedLeft() const noexcept { return {bufL_.data(), written_}; }
    [[nodiscard]] std::span<const float> recordedRight() const noexcept { return {bufR_.data(), written_}; }

    // Non-RT main-loop flush to sandboxed stereo 16-bit WAV file.
    std::expected<std::string, ResampleError> flushToSandboxedWav(
        std::string_view fileName, const SdPathPolicy& policy, PlatformStorageBackend& storage) const;

private:
    StereoResampleRecorder(std::size_t maxFrames, std::uint32_t sampleRate);

    std::uint32_t sampleRate_;
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    bool armed_{false};
    std::size_t written_{0};
};

} // namespace deluge::adapters::platform
