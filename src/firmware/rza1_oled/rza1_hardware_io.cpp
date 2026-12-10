/*
 * Copyright © 2026 Deluge DDD Fork Contributors
 *
 * This file is part of The Synthstrom Audible Deluge Firmware.
 *
 * The Synthstrom Audible Deluge Firmware is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 */

#include "rza1_hardware_io.hpp"
#include "rza1_oled_dma.hpp"
#include "rza1_uart_dma.hpp"

extern "C" {
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
}

namespace deluge::firmware::rza1 {
namespace {

struct EncoderPinMap final {
	uint8_t pinA;
	uint8_t pinB;
	bool invert;
};

// Exact RZ/A1L Port 1 quadrature encoder pin assignments (matching src/deluge/hid/encoders.cpp).
constexpr std::array<EncoderPinMap, 6> kEncoderPins{{
	{8u, 10u, false},  // ScrollY
	{11u, 12u, false}, // ScrollX
	{6u, 7u, true},    // Tempo
	{3u, 2u, true},    // Select
	{5u, 4u, false},   // Mod1 (upper Gold Knob)
	{0u, 15u, false},  // Mod0 (lower Gold Knob)
}};

} // namespace

void HardwareEncoderBank::init() noexcept {
	for (std::size_t i = 0; i < kEncoderPins.size(); ++i) {
		const auto& m = kEncoderPins[i];
		setPinAsInput(1u, m.pinA);
		setPinAsInput(1u, m.pinB);
		states_[i].initialize(readInput(1u, m.pinA) != 0u, readInput(1u, m.pinB) != 0u);
	}
}

void HardwareEncoderBank::samplePins() noexcept {
	for (std::size_t i = 0; i < kEncoderPins.size(); ++i) {
		const auto& m = kEncoderPins[i];
		(void)states_[i].observe(readInput(1u, m.pinA) != 0u, readInput(1u, m.pinB) != 0u, m.invert);
	}
}

EncoderDeltas HardwareEncoderBank::consumeDeltas() noexcept {
	EncoderDeltas d{};
	d.scrollY = states_[0].consumeDetents(4);
	d.scrollX = states_[1].consumeDetents(4);
	d.tempo = states_[2].consumeDetents(4);
	d.select = states_[3].consumeDetents(4);
	d.mod1 = states_[4].consumeRawSteps();
	d.mod0 = states_[5].consumeRawSteps();
	return d;
}

std::size_t streamNextPadColumnPairToPic(
	const deluge::adapters::ui::PadGridRgbFrame& frame,
	std::size_t nextPairIdx,
	uint8_t maxBrightness) noexcept {
	using deluge::adapters::ui::PadGridRgbFrame;
	if (uartDma().txFreeSpace(UartPort::Pic) < (PadGridRgbFrame::kPicPairPacketBytes + 16u)) {
		return nextPairIdx;
	}
	const std::size_t pair = nextPairIdx % PadGridRgbFrame::kColumnPairs;
	std::array<uint8_t, PadGridRgbFrame::kPicPairPacketBytes> pkt{};
	frame.encodePicColumnPairPacket(pair, pkt, maxBrightness);
	for (uint8_t b : pkt) {
		uartDma().enqueueTxByte(UartPort::Pic, b);
	}
	uartDma().flushTxIfIdle(UartPort::Pic);
	return (pair + 1u) % PadGridRgbFrame::kColumnPairs;
}

void sendDinMidiRealtimeByte(uint8_t byte) noexcept {
	if (uartDma().txFreeSpace(UartPort::Midi) < 4u) return;
	uartDma().enqueueTxByte(UartPort::Midi, byte);
	uartDma().flushTxIfIdle(UartPort::Midi);
}

void sendDinMidiChannelMsg(uint8_t status, uint8_t data1, uint8_t data2) noexcept {
	if (uartDma().txFreeSpace(UartPort::Midi) < 6u) return;
	uartDma().enqueueTxByte(UartPort::Midi, status);
	uartDma().enqueueTxByte(UartPort::Midi, static_cast<uint8_t>(data1 & 0x7Fu));
	uartDma().enqueueTxByte(UartPort::Midi, static_cast<uint8_t>(data2 & 0x7Fu));
	uartDma().flushTxIfIdle(UartPort::Midi);
}

void sendPhysicalCvVoltageCode(uint8_t cvChannel, uint16_t dacCode16) noexcept {
	if (cvChannel >= 2u) return;
	const uint32_t word = (static_cast<uint32_t>(0b00110000u | (1u << cvChannel)) << 24)
	                    | (static_cast<uint32_t>(dacCode16) << 8);
	oledSpiController().submitCvWord(word);
}

void setPhysicalGateOutput(uint8_t gateChannel, bool high, bool sTrig) noexcept {
	if (gateChannel >= 4u) return;
	static constexpr uint8_t kGatePorts[4] = {2u, 2u, 2u, 4u};
	static constexpr uint8_t kGatePins[4] = {7u, 8u, 9u, 0u};
	// Deluge gate pins are active-low for V-Trig (high => pin=0), inverted for S-Trig.
	const bool pinHigh = (high == sTrig);
	setOutputState(kGatePorts[gateChannel], kGatePins[gateChannel], pinHigh ? 1 : 0);
}

std::size_t pollDinMidiInput(
	deluge::adapters::io::DinMidiByteParser& parser,
	deluge::adapters::io::DinMidiEvent* out,
	std::size_t maxEvents,
	std::size_t maxBytes) noexcept {
	std::size_t count = 0u;
	uint8_t raw = 0u;
	for (std::size_t i = 0; i < maxBytes && count < maxEvents && uartDma().popRxByte(UartPort::Midi, raw); ++i) {
		if (auto ev = parser.feed(raw)) {
			out[count++] = *ev;
		}
	}
	return count;
}

} // namespace deluge::firmware::rza1
