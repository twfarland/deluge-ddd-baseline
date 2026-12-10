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

enum class UartPort : uint8_t {
	Pic = 0,
	Midi = 1,
	Count = 2
};

// Clean, race-free C++23 SCIF UART DMA controller for PIC and 5-pin DIN MIDI.
// Replaces legacy src/deluge/drivers/uart/uart.c + src/RZA1/uart/sio_char.c,
// closing the unguarded txSending/shouldDoConsecutiveTransferAfter race via critical sections.
class ScifUartDmaController final {
public:
	void initPeripheral(UartPort port, uint32_t baudRate) noexcept;
	void setBaudRate(UartPort port, uint32_t baudRate) noexcept;
	void initDmaChannels() noexcept;

	void enqueueTxByte(UartPort port, uint8_t byte) noexcept;
	void flushTxIfIdle(UartPort port) noexcept;
	void waitTxIdle(UartPort port) const noexcept;

	[[nodiscard]] std::size_t txFreeSpace(UartPort port) const noexcept;
	[[nodiscard]] bool popRxByte(UartPort port, uint8_t& out) noexcept;

	void onTxDmaCompleteIsr(UartPort port) noexcept;

private:
	struct PortState final {
		std::atomic<uint16_t> txWritePos{0};
		std::atomic<uint16_t> txReadPos{0};
		uint16_t txReadPosAfterTransfer{0};
		std::atomic<bool> txSending{false};
		bool pendingFollowUp{false};
		uint16_t rxReadOffset{0};
	};

	bool armNextTxTransferLocked(UartPort port) noexcept;

	PortState ports_[2]{};
};

ScifUartDmaController& uartDma() noexcept;

} // namespace deluge::firmware::rza1
