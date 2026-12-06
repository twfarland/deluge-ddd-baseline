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

extern "C" {
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
#include "RZA1/uart/sio_char.h"
#include "deluge/drivers/uart/uart.h"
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
	if (uartGetTxBufferSpace(UART_ITEM_PIC) < static_cast<int32_t>(PadGridRgbFrame::kPicPairPacketBytes + 16u)) {
		return nextPairIdx;
	}
	const std::size_t pair = nextPairIdx % PadGridRgbFrame::kColumnPairs;
	std::array<uint8_t, PadGridRgbFrame::kPicPairPacketBytes> pkt{};
	frame.encodePicColumnPairPacket(pair, pkt, maxBrightness);
	for (uint8_t b : pkt) {
		bufferPICUart(b);
	}
	uartFlushIfNotSending(UART_ITEM_PIC);
	return (pair + 1u) % PadGridRgbFrame::kColumnPairs;
}

void sendDinMidiRealtimeByte(uint8_t byte) noexcept {
	if (uartGetTxBufferSpace(UART_ITEM_MIDI) < 4) {
		return;
	}
	bufferMIDIUart(static_cast<char>(byte));
	uartFlushIfNotSending(UART_ITEM_MIDI);
}

std::size_t pollDinMidiInput(
	deluge::adapters::io::DinMidiByteParser& parser,
	deluge::adapters::io::DinMidiEvent* out,
	std::size_t maxEvents,
	std::size_t maxBytes) noexcept {
	std::size_t count = 0u;
	char raw = 0;
	for (std::size_t i = 0; i < maxBytes && count < maxEvents && uartGetChar(UART_ITEM_MIDI, &raw); ++i) {
		if (auto ev = parser.feed(static_cast<uint8_t>(raw))) {
			out[count++] = *ev;
		}
	}
	return count;
}

} // namespace deluge::firmware::rza1
