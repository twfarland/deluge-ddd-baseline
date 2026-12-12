// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "midi_cc_clock_sync.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace deluge::firmware::rza1 {

// Clean C++23 RZ/A1L USB0 USB-MIDI 1.0 Class-Compliant Device Adapter (zero dynamic allocation).
// Uses domain io::encodeUsbMidiPacket / io::decodeUsbMidiPacket over fixed 32-packet rings.
// Physical USB0 PHY enumeration on RZ/A1L silicon remains hardware-unverified until cable test.
class UsbMidiDeviceHal final {
public:
    static constexpr std::size_t kRingCapacity = 32u;

    void initPeripheral() noexcept;
    void servicePipes() noexcept;

    bool enqueueTxEvent(const adapters::io::DinMidiEvent& ev) noexcept;
    bool pushRxPacketFromUsb(std::uint32_t pkt) noexcept;
    std::size_t popRxEvents(adapters::io::DinMidiEvent* outEvents, std::size_t maxEvents) noexcept;

    [[nodiscard]] bool configured() const noexcept { return configured_; }
    [[nodiscard]] std::size_t txPending() const noexcept { return txCount_; }
    [[nodiscard]] std::size_t rxPending() const noexcept { return rxCount_; }

private:
    std::array<std::uint32_t, kRingCapacity> rxRing_{};
    std::size_t rxHead_{0};
    std::size_t rxTail_{0};
    std::size_t rxCount_{0};

    std::array<std::uint32_t, kRingCapacity> txRing_{};
    std::size_t txHead_{0};
    std::size_t txTail_{0};
    std::size_t txCount_{0};

    bool configured_{false};
};

} // namespace deluge::firmware::rza1
