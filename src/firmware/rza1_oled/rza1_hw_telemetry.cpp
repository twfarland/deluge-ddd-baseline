// SPDX-License-Identifier: GPL-3.0-or-later
#include "rza1_hw_telemetry.hpp"

extern "C" {
#include "RZA1/gpio/gpio.h"
#include "RZA1/system/iodefine.h"
}

namespace deluge::firmware::rza1 {

BatteryReading BatteryAdcMonitor::pollHardware() noexcept {
    last_ = adapters::io::batteryReadingFromRaw12(readBatteryAdcRaw12());
    return last_;
}

bool readTriggerClockInPin() noexcept {
    // Deluge Trigger Clock Input jack routed to P1.14 (hardware-unverified on physical silicon).
    return readInput(1, 14) != 0;
}

std::uint16_t readBatteryAdcRaw12() noexcept {
    // RZ/A1L SAR ADC channel 0 (upper 12 bits of ADDRA; hardware-unverified on physical silicon).
    return static_cast<std::uint16_t>((ADC.ADDRA >> 4u) & 0x0FFFu);
}

} // namespace deluge::firmware::rza1
