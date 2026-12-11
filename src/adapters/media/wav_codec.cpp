// SPDX-License-Identifier: GPL-3.0-or-later
#include "wav_codec.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace deluge::adapters::media {
namespace {

std::uint16_t readLe16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) |
        (static_cast<std::uint16_t>(p[1]) << 8u));
}

std::uint32_t readLe32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

void writeLe16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
}

void writeLe32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}

float decodeSample(const std::uint8_t* p, std::uint16_t audioFormat, std::uint16_t bitsPerSample) noexcept {
    if (audioFormat == 1u && bitsPerSample == 16u) {
        const std::int16_t s = static_cast<std::int16_t>(readLe16(p));
        return std::clamp(static_cast<float>(s) / 32768.0f, -1.0f, 1.0f);
    }
    if (audioFormat == 1u && bitsPerSample == 24u) {
        std::int32_t v = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(p[0]) |
            (static_cast<std::uint32_t>(p[1]) << 8u) |
            (static_cast<std::uint32_t>(p[2]) << 16u));
        if ((v & 0x00800000) != 0) v |= static_cast<std::int32_t>(0xFF000000u);
        return std::clamp(static_cast<float>(v) / 8388608.0f, -1.0f, 1.0f);
    }
    // audioFormat == 3u && bitsPerSample == 32u (IEEE float)
    const std::uint32_t raw = readLe32(p);
    float f = 0.0f;
    std::memcpy(&f, &raw, sizeof(float));
    if (!std::isfinite(f)) return 0.0f;
    return std::clamp(f, -1.0f, 1.0f);
}

struct ParsedWavHeader final {
    std::uint16_t audioFormat{0};
    std::uint16_t numChannels{0};
    std::uint32_t sampleRate{0};
    std::uint16_t bitsPerSample{0};
    std::size_t dataOffset{0};
    std::size_t dataSize{0};
};

std::expected<ParsedWavHeader, WavError> parseWavChunks(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < 12u) return std::unexpected(WavError::InvalidHeader);
    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return std::unexpected(WavError::InvalidHeader);
    }

    ParsedWavHeader hdrOut{};
    bool foundFmt = false;
    bool foundData = false;
    std::size_t pos = 12u;
    while (pos + 8u <= bytes.size()) {
        const std::uint8_t* hdr = bytes.data() + pos;
        const std::uint32_t chunkSize = readLe32(hdr + 4);
        const std::size_t chunkStart = pos + 8u;
        if (chunkSize > bytes.size() - chunkStart) return std::unexpected(WavError::TruncatedData);

        if (std::memcmp(hdr, "fmt ", 4) == 0) {
            if (chunkSize < 16u) return std::unexpected(WavError::InvalidHeader);
            hdrOut.audioFormat = readLe16(bytes.data() + chunkStart + 0);
            hdrOut.numChannels = readLe16(bytes.data() + chunkStart + 2);
            hdrOut.sampleRate = readLe32(bytes.data() + chunkStart + 4);
            hdrOut.bitsPerSample = readLe16(bytes.data() + chunkStart + 14);
            foundFmt = true;
        } else if (std::memcmp(hdr, "data", 4) == 0) {
            hdrOut.dataOffset = chunkStart;
            hdrOut.dataSize = chunkSize;
            foundData = true;
            if (foundFmt) break;
        }

        const std::size_t padded = static_cast<std::size_t>(chunkSize) + (chunkSize & 1u);
        if (padded > bytes.size() - chunkStart) break;
        pos = chunkStart + padded;
    }
    if (!foundFmt || !foundData) return std::unexpected(WavError::InvalidHeader);
    return hdrOut;
}

} // namespace

std::expected<DecodedWav, WavError> decodeWavBytes(
    std::span<const std::uint8_t> bytes,
    std::size_t maxFrames) {
    auto parsed = parseWavChunks(bytes);
    if (!parsed) return std::unexpected(parsed.error());
    const ParsedWavHeader& h = *parsed;

    const bool validFmt =
        (h.audioFormat == 1u && (h.bitsPerSample == 16u || h.bitsPerSample == 24u)) ||
        (h.audioFormat == 3u && h.bitsPerSample == 32u);
    if (!validFmt || (h.numChannels != 1u && h.numChannels != 2u) || h.sampleRate < 8000u || h.sampleRate > 192000u) {
        return std::unexpected(WavError::UnsupportedFormat);
    }

    const std::size_t bytesPerSample = static_cast<std::size_t>(h.bitsPerSample) / 8u;
    const std::size_t bytesPerFrame = bytesPerSample * static_cast<std::size_t>(h.numChannels);
    if (bytesPerFrame == 0u || (h.dataSize % bytesPerFrame) != 0u) return std::unexpected(WavError::TruncatedData);

    const std::size_t totalFrames = h.dataSize / bytesPerFrame;
    if (totalFrames == 0u) return std::unexpected(WavError::TruncatedData);
    if (totalFrames > maxFrames) return std::unexpected(WavError::FrameLimitExceeded);

    DecodedWav out{};
    out.sampleRate = h.sampleRate;
    out.sourceChannels = h.numChannels;
    out.bitsPerSample = h.bitsPerSample;
    out.monoSamples.resize(totalFrames);
    out.left.resize(totalFrames);
    out.right.resize(totalFrames);

    const std::uint8_t* ptr = bytes.data() + h.dataOffset;
    for (std::size_t i = 0; i < totalFrames; ++i) {
        const float l = decodeSample(ptr, h.audioFormat, h.bitsPerSample);
        ptr += bytesPerSample;
        const float r = (h.numChannels == 1u) ? l : decodeSample(ptr, h.audioFormat, h.bitsPerSample);
        if (h.numChannels == 2u) ptr += bytesPerSample;
        out.left[i] = l;
        out.right[i] = r;
        out.monoSamples[i] = (h.numChannels == 1u) ? l : 0.5f * (l + r);
    }
    return out;
}

std::expected<std::vector<std::uint8_t>, WavError> encodeStereoWav16(
    std::span<const float> left,
    std::span<const float> right,
    std::uint32_t sampleRate) {
    if (left.size() != right.size() || left.empty() || sampleRate < 8000u || sampleRate > 192000u) {
        return std::unexpected(WavError::InvalidInput);
    }
    const std::uint64_t dataBytes64 = static_cast<std::uint64_t>(left.size()) * 4u;
    if (dataBytes64 > 0x7FFFFFF0ULL) return std::unexpected(WavError::FrameLimitExceeded);
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(dataBytes64);
    const std::uint32_t riffSize = 36u + dataBytes;

    std::vector<std::uint8_t> out;
    out.reserve(44u + dataBytes);

    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    writeLe32(out, riffSize);
    out.insert(out.end(), {'W', 'A', 'V', 'E'});

    out.insert(out.end(), {'f', 'm', 't', ' '});
    writeLe32(out, 16u);                  // PCM fmt chunk size
    writeLe16(out, 1u);                   // PCM format
    writeLe16(out, 2u);                   // stereo
    writeLe32(out, sampleRate);           // sample rate
    writeLe32(out, sampleRate * 4u);      // byte rate (sr * 2ch * 2B)
    writeLe16(out, 4u);                   // block align
    writeLe16(out, 16u);                  // bits per sample

    out.insert(out.end(), {'d', 'a', 't', 'a'});
    writeLe32(out, dataBytes);

    for (std::size_t i = 0; i < left.size(); ++i) {
        const float lf = std::isfinite(left[i]) ? std::clamp(left[i], -1.0f, 1.0f) : 0.0f;
        const float rf = std::isfinite(right[i]) ? std::clamp(right[i], -1.0f, 1.0f) : 0.0f;
        const std::int16_t ls = static_cast<std::int16_t>(std::lround(lf * 32767.0f));
        const std::int16_t rs = static_cast<std::int16_t>(std::lround(rf * 32767.0f));
        writeLe16(out, static_cast<std::uint16_t>(ls));
        writeLe16(out, static_cast<std::uint16_t>(rs));
    }
    return out;
}

} // namespace deluge::adapters::media
