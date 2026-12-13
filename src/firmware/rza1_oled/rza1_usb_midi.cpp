// SPDX-License-Identifier: GPL-3.0-or-later
#include "rza1_usb_midi.hpp"

extern "C" {
#include "RZA1/system/iodefine.h"
}

namespace deluge::firmware::rza1 {

void UsbMidiDeviceHal::initPeripheral() noexcept {
    // Enable RZ/A1L USB0 clock (STBCR7 bit 1) and reset local packet rings.
    CPG.STBCR7 &= static_cast<uint8_t>(~(1u << 1u));
    (void)CPG.STBCR7;
    rxHead_ = rxTail_ = rxCount_ = 0u;
    txHead_ = txTail_ = txCount_ = 0u;
    configured_ = false;
}

bool UsbMidiDeviceHal::enqueueTxEvent(const adapters::io::DinMidiEvent& ev) noexcept {
    if (txCount_ >= kRingCapacity) return false;
    auto pkt = adapters::io::encodeUsbMidiPacket(ev);
    if (!pkt) return false;
    txRing_[txHead_] = *pkt;
    if (++txHead_ >= kRingCapacity) txHead_ = 0u;
    ++txCount_;
    return true;
}

bool UsbMidiDeviceHal::pushRxPacketFromUsb(std::uint32_t pkt) noexcept {
    if (rxCount_ >= kRingCapacity) return false;
    rxRing_[rxHead_] = pkt;
    if (++rxHead_ >= kRingCapacity) rxHead_ = 0u;
    ++rxCount_;
    return true;
}

std::size_t UsbMidiDeviceHal::popRxEvents(
    adapters::io::DinMidiEvent* outEvents, std::size_t maxEvents) noexcept {
    if (outEvents == nullptr || maxEvents == 0u) return 0u;
    std::size_t written = 0u;
    while (rxCount_ > 0u && written < maxEvents) {
        const auto pkt = rxRing_[rxTail_];
        if (++rxTail_ >= kRingCapacity) rxTail_ = 0u;
        --rxCount_;
        if (auto ev = adapters::io::decodeUsbMidiPacket(pkt)) {
            outEvents[written++] = *ev;
        }
    }
    return written;
}

void UsbMidiDeviceHal::servicePipes() noexcept {
    // Poll USB0 INTSTS0 DVSQ (Device State) to detect Configured state (0x0030).
    const std::uint16_t dvsq = static_cast<std::uint16_t>((USB200.INTSTS0 >> 4u) & 0x07u);
    configured_ = (dvsq == 3u);
    if (!configured_) return;

    // Drain up to 4 pending TX 4-byte USB-MIDI packets when USB0 D0FIFO is ready (FRDY).
    for (std::size_t i = 0; i < 4u && txCount_ > 0u; ++i) {
        if ((USB200.D0FIFOCTR & 0x2000u) == 0u) break;
        USB200.D0FIFO.UINT32 = txRing_[txTail_];
        if (++txTail_ >= kRingCapacity) txTail_ = 0u;
        --txCount_;
    }

    // Pull up to 4 incoming RX 4-byte USB-MIDI packets when USB0 D1FIFO is ready (FRDY + DTLN >= 4).
    for (std::size_t i = 0; i < 4u && rxCount_ < kRingCapacity; ++i) {
        const std::uint16_t ctr = USB200.D1FIFOCTR;
        if ((ctr & 0x2000u) == 0u || (ctr & 0x01FFu) < 4u) break;
        (void)pushRxPacketFromUsb(USB200.D1FIFO.UINT32);
    }
}

} // namespace deluge::firmware::rza1
