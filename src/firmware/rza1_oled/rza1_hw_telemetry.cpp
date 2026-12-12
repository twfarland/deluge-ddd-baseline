// SPDX-License-Identifier: GPL-3.0-or-later
#include "rza1_hw_telemetry.hpp"
#include <algorithm>

extern "C" {
#include "RZA1/gpio/gpio.h"
#include "RZA1/system/iodefine.h"
}

namespace deluge::firmware::rza1 {

void TriggerClockFollower::reset() noexcept {
    prevHigh_ = false;
    hasPrevEdge_ = false;
    prevEdgeSamples_ = 0u;
    intervals_.fill(0u);
    intervalCount_ = 0u;
    intervalIdx_ = 0u;
}

std::optional<std::uint16_t> TriggerClockFollower::samplePin(
    bool pinHigh, std::uint64_t nowSamples, std::uint32_t sampleRate, std::uint8_t ppqn) noexcept {
    const bool rising = pinHigh && !prevHigh_;
    prevHigh_ = pinHigh;
    if (!rising || sampleRate == 0u) return std::nullopt;

    const std::uint8_t clampedPpqn = std::clamp<std::uint8_t>(ppqn, 1u, 24u);
    if (!hasPrevEdge_) {
        hasPrevEdge_ = true;
        prevEdgeSamples_ = nowSamples;
        return std::nullopt;
    }

    const std::uint64_t delta = (nowSamples > prevEdgeSamples_) ? (nowSamples - prevEdgeSamples_) : 0u;
    prevEdgeSamples_ = nowSamples;
    // Reject debounce glitches (< 10 ms) or stale pauses (> 4 s)
    const std::uint64_t minDelta = static_cast<std::uint64_t>(sampleRate) / 100u;
    const std::uint64_t maxDelta = static_cast<std::uint64_t>(sampleRate) * 4u;
    if (delta < minDelta || delta > maxDelta) return std::nullopt;

    intervals_[intervalIdx_] = delta;
    if (++intervalIdx_ >= intervals_.size()) intervalIdx_ = 0u;
    if (intervalCount_ < intervals_.size()) ++intervalCount_;

    std::uint64_t sum = 0u;
    for (std::size_t i = 0; i < intervalCount_; ++i) sum += intervals_[i];
    const std::uint64_t avgDelta = sum / intervalCount_;
    if (avgDelta == 0u) return std::nullopt;

    const std::uint64_t num = static_cast<std::uint64_t>(sampleRate) * 60ULL;
    const std::uint64_t den = avgDelta * static_cast<std::uint64_t>(clampedPpqn);
    const std::uint64_t bpm = (num + den / 2u) / den;
    lastBpm_ = static_cast<std::uint16_t>(std::clamp<std::uint64_t>(bpm, 20ULL, 300ULL));
    return lastBpm_;
}

BatteryReading BatteryAdcMonitor::fromRaw12Bit(std::uint16_t raw12) noexcept {
    const std::uint32_t clamped = std::min<std::uint32_t>(raw12, 4095u);
    // Deluge 3.3V ADC reference with 1:2 battery resistor divider -> full-scale ~6600 mV.
    const auto mv = static_cast<std::uint16_t>((clamped * 6600u + 2047u) / 4095u);
    std::uint8_t pct = 0u;
    if (mv >= kFullMv) pct = 100u;
    else if (mv > kEmptyMv) {
        pct = static_cast<std::uint8_t>(((mv - kEmptyMv) * 100u) / (kFullMv - kEmptyMv));
    }
    return BatteryReading{mv, pct, mv < kLowWarnMv};
}

BatteryReading BatteryAdcMonitor::pollHardware() noexcept {
    last_ = fromRaw12Bit(readBatteryAdcRaw12());
    return last_;
}

bool readTriggerClockInPin() noexcept {
    // Deluge Trigger Clock Input jack routed to P1.14 (hardware-unverified on physical silicon).
    return readInput(1, 14) != 0;
}

std::uint16_t readBatteryAdcRaw12() noexcept {
    // RZ/A1L SAR ADC channel 0 (upper 12 bits of ADDR0; hardware-unverified on physical silicon).
    return static_cast<std::uint16_t>((ADC.ADDRA >> 4u) & 0x0FFFu);
}

} // namespace deluge::firmware::rza1
