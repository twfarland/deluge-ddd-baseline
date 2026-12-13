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

#include "platform_shell.hpp"
#include <array>
#include <cstdint>

namespace deluge::firmware::rza1 {

// Initializes RZ/A1L SSI0 pins, MTU2 timers (slow/fast/superfast), MIDI/PIC UART DMA, and SDHI pins.
void initBoardClocksUartAndSdPins() noexcept;

// Initializes PIC UART full speed, RSPI0 SSD1309 OLED DMA, SSI0 I2S DMA, and audio codec/speaker GPIO.
void initBoardOledAndAudioHardware() noexcept;

// Polls line-out/headphone jack sense pins and switches internal speaker amp accordingly.
void updateSpeakerJackRouting() noexcept;

// Zero-allocation full-duplex SSI0 I2S DMA stereo audio pump (Q31 uncached TX + RX capture).
class SsiAudioDmaPump final {
public:
	void reset() noexcept;
	void pump(deluge::adapters::platform::DelugeApplicationShell* shell) noexcept;

	[[nodiscard]] uint32_t maxIsrUs() const noexcept { return maxIsrUs_; }
	[[nodiscard]] uint32_t xrunCount() const noexcept { return xrunCount_; }
	[[nodiscard]] float lastInputPeak() const noexcept { return lastInputPeak_; }

private:
	void captureRxRingFrames(std::size_t frameCount) noexcept;
	void writeTxRingFrames(std::size_t frameCount) noexcept;

	int32_t* writePtr_{nullptr};
	const int32_t* rxReadPtr_{nullptr};
	std::array<float, deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames> mixL_{};
	std::array<float, deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames> mixR_{};
	std::array<float, deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames> inL_{};
	std::array<float, deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames> inR_{};
	uint16_t lastPumpFastTick_{0};
	std::size_t leadFrames_{0};
	uint32_t maxIsrUs_{0};
	uint32_t xrunCount_{0};
	float lastInputPeak_{0.0f};
};

} // namespace deluge::firmware::rza1
