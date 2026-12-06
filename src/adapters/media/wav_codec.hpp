// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::adapters::media {

enum class WavError {
    InvalidHeader,
    UnsupportedFormat,
    TruncatedData,
    FrameLimitExceeded,
    InvalidInput
};

struct DecodedWav final {
    std::uint32_t sampleRate{44100};
    std::uint16_t sourceChannels{1};
    std::uint16_t bitsPerSample{16};
    // Normalized mono mix (exact channel 0 if mono; (L+R)*0.5 if stereo) for ClusterSampleCache.
    std::vector<float> monoSamples;
    // Full stereo channels (if mono source, left == right == monoSamples).
    std::vector<float> left;
    std::vector<float> right;
};

// Pure byte-span RIFF WAV decoder (16-bit PCM, 24-bit PCM, 32-bit IEEE float; mono/stereo).
// Zero filesystem or global state dependencies; bounded by maxFrames to prevent OOM.
std::expected<DecodedWav, WavError> decodeWavBytes(
    std::span<const std::uint8_t> bytes,
    std::size_t maxFrames = 44100u * 60u);

// Pure byte-span canonical 16-bit stereo RIFF WAV encoder.
std::expected<std::vector<std::uint8_t>, WavError> encodeStereoWav16(
    std::span<const float> left,
    std::span<const float> right,
    std::uint32_t sampleRate = 44100u);

} // namespace deluge::adapters::media
