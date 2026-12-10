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

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace deluge::firmware::rza1 {

// Explicit state machine for the shared RSPI0 bus (SSD1309 OLED DMA + priority CV DAC).
// Replaces legacy src/deluge/drivers/oled/oled.c and src/RZA1/oled/oled_low_level.c.
// Enforces single-in-flight OLED DMA ownership (Quint-verified in oled_dma_handshake.qnt).
enum class OledBusPhase : uint8_t {
	Idle = 0,
	PendingSelect,
	WaitingSelectAck,
	WaitingSelectDelay,
	DmaSending,
	PendingDeselect,
	WaitingDeselectAck,
	WaitingDeselectDelay,
	CvSending,
};

class OledSpiDmaController final {
public:
	void initSpiAndDma() noexcept;
	void initDisplayRegisters() noexcept;

	// True only when no OLED frame or CV transfer is queued, handshaking, or in DMA flight.
	[[nodiscard]] bool isIdle() const noexcept;

	// Submits a single cache-aligned OLED framebuffer (must remain immutable until isIdle() returns true).
	// Returns false cleanly without mutating hardware state if the bus is busy.
	[[nodiscard]] bool submitFrame(const uint8_t* frameData, std::size_t frameBytes) noexcept;

	// Priority CV DAC transfer (preempts OLED at the next inter-transfer boundary).
	void submitCvWord(uint32_t word) noexcept;

	// Main-loop pump: drives PIC UART SELECT/DESELECT retries, 3ms settling timer, and 50ms DMA watchdog.
	void pollRoutine() noexcept;

	// Feeds a received PIC UART byte; returns true if consumed as an expected OLED SELECT/DESELECT ack.
	[[nodiscard]] bool handlePicAckByte(uint8_t picByte) noexcept;

	// ISR entrypoints (wired to RZ/A1L DMA completion IRQ and RSPI0 RX-complete IRQ).
	void onOledDmaCompleteIsr() noexcept;
	void onCvSpiCompleteIsr() noexcept;

private:
	void startOledDmaTransfer() noexcept;
	void completeDeselect() noexcept;
	void sendPicHandshakeByte(uint8_t msg, OledBusPhase waitingPhase) noexcept;
	bool startPriorityCvIfPendingLocked() noexcept;
	void writeCvWordToSpi(uint32_t word) noexcept;

	std::atomic<OledBusPhase> phase_{OledBusPhase::Idle};
	const uint8_t* activeFramePtr_{nullptr};
	uint32_t activeFrameBytes_{0};

	uint16_t handshakeTimeoutTick_{0};
	uint16_t settleDueTick_{0};
	uint16_t dmaWatchdogDueTick_{0};
	bool dmaWatchdogArmed_{false};

	std::atomic<bool> cvPending_{false};
	uint32_t cvPendingWord_{0};
};

OledSpiDmaController& oledSpiController() noexcept;

} // namespace deluge::firmware::rza1
