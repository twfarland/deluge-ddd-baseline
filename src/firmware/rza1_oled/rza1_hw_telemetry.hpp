// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "hw_telemetry.hpp"
#include <cstdint>

namespace deluge::firmware::rza1 {

using adapters::io::BatteryReading;
using adapters::io::TriggerClockFollower;

// Thin RZ/A1L hardware probe wrapper over pure adapters::io::batteryReadingFromRaw12.
class BatteryAdcMonitor final {
public:
    [[nodiscard]] BatteryReading pollHardware() noexcept;
    [[nodiscard]] BatteryReading lastReading() const noexcept { return last_; }

private:
    BatteryReading last_{};
};

// Hardware pin / ADC register probes (RZ/A1L silicon; hardware-unverified on physical PCB).
[[nodiscard]] bool readTriggerClockInPin() noexcept;
[[nodiscard]] std::uint16_t readBatteryAdcRaw12() noexcept;

} // namespace deluge::firmware::rza1
