// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "performance.hpp"

namespace deluge::core {
struct SampleFrameTag;
struct SampleRateTag;
struct BPMTag;
struct TicksPerQuarterTag;
using SampleFrame = CheckedValue<SampleFrameTag, std::uint64_t, 0, UINT64_MAX>;
using SampleRate = CheckedValue<SampleRateTag, std::uint32_t, 8000, 192000>;
using BPM = CheckedValue<BPMTag, std::uint16_t, 1, 999>;
using TicksPerQuarter = CheckedValue<TicksPerQuarterTag, std::uint16_t, 1, 960>;
enum class SampleClockError { BeforeOrigin, TimeOverflow, EventLimit, InvalidEvent };
// Explicit immutable value; never discovers a transport, tempo or device.
struct SampleClock final {
    SampleRate rate;
    BPM bpm;
    TicksPerQuarter ticksPerQuarter;
    AbsoluteTick tickOrigin;
    SampleFrame sampleOrigin;
    std::expected<SampleFrame, SampleClockError> map(AbsoluteTick) const;
    bool operator==(const SampleClock&) const = default;
};
struct SampleEvent final {
    SampleFrame frame;
    EventKind kind;
    EventIdentity identity;
    Pitch pitch;
    Velocity velocity;
    bool operator==(const SampleEvent&) const = default;
};
// Limit precedes allocation and traversal. Other validation is in input order.
// Exact order (including quantization collisions) is retained. Exceptions and
// errors leave the clock and immutable inputs unchanged; no partial output.
std::expected<std::vector<SampleEvent>, SampleClockError> mapSampleEvents(
    const SampleClock&, std::span<const TimedEvent>, std::size_t eventLimit);
} // namespace deluge::core
