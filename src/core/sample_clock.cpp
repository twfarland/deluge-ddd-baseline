// SPDX-License-Identifier: GPL-3.0-or-later
#include "sample_clock.hpp"

namespace deluge::core {
std::expected<SampleFrame, SampleClockError> SampleClock::map(AbsoluteTick tick) const {
    if (tick.value() < tickOrigin.value()) return std::unexpected(SampleClockError::BeforeOrigin);
    const std::uint64_t delta = tick.value() - tickOrigin.value();
    const std::uint64_t numerator = static_cast<std::uint64_t>(rate.value()) * 60;
    const std::uint64_t denominator = static_cast<std::uint64_t>(bpm.value()) * ticksPerQuarter.value();
    const auto quotient = delta / denominator;
    const auto remainder = delta % denominator;
    // remainder < 959040 and numerator <= 11520000: their product fits
    // uint64_t. Only the final whole product/additions need overflow checks.
    const auto fractional = remainder * numerator / denominator;
    const auto available = UINT64_MAX - sampleOrigin.value();
    if (quotient > available / numerator) return std::unexpected(SampleClockError::TimeOverflow);
    const auto whole = quotient * numerator;
    if (fractional > available - whole) return std::unexpected(SampleClockError::TimeOverflow);
    return *SampleFrame::create(sampleOrigin.value() + whole + fractional);
}
std::expected<std::vector<SampleEvent>, SampleClockError> mapSampleEvents(
    const SampleClock& clock, std::span<const TimedEvent> events, std::size_t eventLimit) {
    if (events.size() > eventLimit) return std::unexpected(SampleClockError::EventLimit);
    std::vector<SampleEvent> result;
    result.reserve(events.size());
    std::optional<AbsoluteTick> previous;
    for (const auto& event : events) {
        if ((previous && event.tick.value() < previous->value()) ||
            (event.kind != EventKind::On && event.kind != EventKind::Off) ||
            (event.kind == EventKind::On && event.identity.onset != event.tick) ||
            (event.kind == EventKind::Off && event.identity.onset.value() > event.tick.value())) {
            return std::unexpected(SampleClockError::InvalidEvent);
        }
        auto frame = clock.map(event.tick);
        if (!frame) return std::unexpected(frame.error());
        result.push_back({*frame, event.kind, event.identity, event.pitch, event.velocity});
        previous = event.tick;
    }
    return result;
}
} // namespace deluge::core
