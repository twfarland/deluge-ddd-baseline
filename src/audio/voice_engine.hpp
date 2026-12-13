// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "patch.hpp"
#include "sample_clock.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>

namespace deluge::audio {

enum class EngineError {
    InvalidSampleRate,
    InvalidCapacity,
    InvalidRange,
    NonContiguousBegin,
    BufferTooSmall,
    UnorderedEvents,
    EventOutOfRange,
    VoiceCapacityExceeded,
    DuplicateVoiceIdentity,
    MissingVoiceIdentity,
    DuplicateVoiceOff
};

struct RenderBlockResult final {
    std::size_t framesRendered;
    std::size_t activeVoicesAfter;
    bool operator==(const RenderBlockResult&) const = default;
};

// Shared zero-allocation render window & event-order validator for all stereo voice engines.
inline std::expected<std::size_t, EngineError> validateStereoRenderWindow(
    core::SampleFrame begin,
    core::SampleFrame end,
    core::SampleFrame cursor,
    std::span<const core::SampleEvent> events,
    std::size_t leftSize,
    std::size_t rightSize) noexcept {
    if (end.value() < begin.value()) return std::unexpected(EngineError::InvalidRange);
    if (begin != cursor) return std::unexpected(EngineError::NonContiguousBegin);
    const std::uint64_t frameCount64 = end.value() - begin.value();
    if (!std::in_range<std::size_t>(frameCount64)) return std::unexpected(EngineError::BufferTooSmall);
    const std::size_t frameCount = static_cast<std::size_t>(frameCount64);
    if (leftSize < frameCount || rightSize < frameCount) {
        return std::unexpected(EngineError::BufferTooSmall);
    }
    std::uint64_t prevFrame = begin.value();
    for (const auto& ev : events) {
        const auto f = ev.frame.value();
        if (f < begin.value() || f >= end.value()) return std::unexpected(EngineError::EventOutOfRange);
        if (f < prevFrame) return std::unexpected(EngineError::UnorderedEvents);
        prevFrame = f;
    }
    return frameCount;
}

// Explicit voice-rendering interface over caller-owned buffers.
// Implementations must not read global services, clocks, or device state.
class VoiceEngine {
public:
    virtual ~VoiceEngine() = default;

    virtual std::expected<RenderBlockResult, EngineError> renderBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        std::span<float> monoOut) = 0;

    virtual void reset(core::SampleFrame origin) noexcept = 0;
    virtual core::SampleRate sampleRate() const noexcept = 0;
    virtual core::SampleFrame cursor() const noexcept = 0;
    virtual std::size_t activeVoiceCount() const noexcept = 0;
    virtual std::size_t maxVoices() const noexcept = 0;
};

} // namespace deluge::audio
