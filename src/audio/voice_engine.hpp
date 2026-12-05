// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "patch.hpp"
#include "sample_clock.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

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
