// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace deluge::adapters::io {

// Zero-allocation analog Trigger Clock Input edge-to-BPM follower (Official 4.1.4).
// Pure hardware-free calculation: supply explicit pin state and monotonic sample counter.
class TriggerClockFollower final {
public:
    void reset() noexcept;

    [[nodiscard]] std::optional<std::uint16_t> samplePin(
        bool pinHigh,
        std::uint64_t nowSamples,
        std::uint32_t sampleRate = 44100u,
        std::uint8_t ppqn = 4u) noexcept;

    [[nodiscard]] std::uint16_t lastBpm() const noexcept { return lastBpm_; }

private:
    bool prevHigh_{false};
    bool hasPrevEdge_{false};
    std::uint64_t prevEdgeSamples_{0};
    std::array<std::uint64_t, 4> intervals_{};
    std::size_t intervalCount_{0};
    std::size_t intervalIdx_{0};
    std::uint16_t lastBpm_{120};
};

// Pure 12-bit Battery SAR ADC telemetry reading (millivolts + Li-Ion charge percentage).
struct BatteryReading final {
    static constexpr std::uint16_t kEmptyMv = 3300u;
    static constexpr std::uint16_t kFullMv = 4200u;
    static constexpr std::uint16_t kLowWarnMv = 3400u;

    std::uint16_t millivolts{3800};
    std::uint8_t percent{65};
    bool lowBattery{false};

    bool operator==(const BatteryReading&) const = default;
};

[[nodiscard]] BatteryReading batteryReadingFromRaw12(std::uint16_t raw12) noexcept;

} // namespace deluge::adapters::io
