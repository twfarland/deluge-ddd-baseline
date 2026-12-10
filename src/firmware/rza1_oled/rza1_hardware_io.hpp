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

#pragma once

#include "din_midi_stream.hpp"
#include "pad_grid_renderer.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace deluge::firmware::rza1 {

enum class HardwareEncoder : std::size_t {
	ScrollY = 0,
	ScrollX = 1,
	Tempo = 2,
	Select = 3,
	Mod1 = 4,
	Mod0 = 5,
	Count = 6
};

struct EncoderDeltas final {
	int8_t scrollY{0};
	int8_t scrollX{0};
	int8_t tempo{0};
	int8_t select{0};
	int8_t mod1{0};
	int8_t mod0{0};
};

class HardwareEncoderBank final {
public:
	void init() noexcept;
	void samplePins() noexcept;
	[[nodiscard]] EncoderDeltas consumeDeltas() noexcept;

private:
	std::array<deluge::adapters::ui::QuadratureEncoderState, 6> states_{};
};

// Streams one 49-byte PIC column-pair packet per call when PIC UART TX buffer has room.
// Returns the next pair index (0..8) to send on the following call.
std::size_t streamNextPadColumnPairToPic(
	const deluge::adapters::ui::PadGridRgbFrame& frame,
	std::size_t nextPairIdx,
	uint8_t maxBrightness = 64u) noexcept;

// Sends a single 1-byte System Real-Time MIDI message (0xF8 Clock, 0xFA Start, 0xFC Stop) on 5-pin DIN Out.
void sendDinMidiRealtimeByte(uint8_t byte) noexcept;

// Sends a 3-byte Channel Voice MIDI message (e.g. NoteOn/NoteOff/CC) on 5-pin DIN Out.
void sendDinMidiChannelMsg(uint8_t status, uint8_t data1, uint8_t data2) noexcept;

// Sets one of the 2 physical 16-bit CV DAC channels (0 or 1) via priority shared RSPI0 bus.
void sendPhysicalCvVoltageCode(uint8_t cvChannel, uint16_t dacCode16) noexcept;

// Switches one of the 4 physical Gate GPIO outputs (0..3; 2=Run, 3=Clock).
void setPhysicalGateOutput(uint8_t gateChannel, bool high, bool sTrig = false) noexcept;

// Drains up to `maxBytes` from 5-pin DIN MIDI UART RX into `parser` and writes decoded events into `out`.
std::size_t pollDinMidiInput(
	deluge::adapters::io::DinMidiByteParser& parser,
	deluge::adapters::io::DinMidiEvent* out,
	std::size_t maxEvents,
	std::size_t maxBytes = 16u) noexcept;

} // namespace deluge::firmware::rza1
