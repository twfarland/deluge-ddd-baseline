// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace deluge::firmware::rza1 {

// Zero-allocation analog Trigger Clock Input edge-to-BPM follower (Official 4.1.4).
// Measures rising edges on the Trigger Clock In jack (configurable 1..24 PPQN) and outputs smoothed BPM [20..300].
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

// Pure RZ/A1L 12-bit Battery SAR ADC telemetry converter (millivolts + Li-Ion charge percentage).
struct BatteryReading final {
    std::uint16_t millivolts{3800};
    std::uint8_t percent{65};
    bool lowBattery{false};
};

class BatteryAdcMonitor final {
public:
    static constexpr std::uint16_t kEmptyMv = 3300u;
    static constexpr std::uint16_t kFullMv = 4200u;
    static constexpr std::uint16_t kLowWarnMv = 3400u;

    [[nodiscard]] static BatteryReading fromRaw12Bit(std::uint16_t raw12) noexcept;
    [[nodiscard]] BatteryReading pollHardware() noexcept;
    [[nodiscard]] BatteryReading lastReading() const noexcept { return last_; }

private:
    BatteryReading last_{};
};

// Hardware pin / ADC register probes (implemented for RZ/A1L silicon; hardware-unverified on physical PCB).
[[nodiscard]] bool readTriggerClockInPin() noexcept;
[[nodiscard]] std::uint16_t readBatteryAdcRaw12() noexcept;

} // namespace deluge::firmware::rza1
