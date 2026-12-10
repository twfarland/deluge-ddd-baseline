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

#include "rza1_oled_dma.hpp"

extern "C" {
#include "OSLikeStuff/timers_interrupts/timers_interrupts.h"
#include "RZA1/cache/cache.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
#include "RZA1/mtu/mtu.h"
#include "RZA1/rspi/rspi.h"
#include "RZA1/system/iodefines/rspi_iodefine.h"
#include "RZA1/uart/sio_char.h"
#include "definitions.h"
#include "deluge/drivers/dmac/dmac.h"
#include "deluge/drivers/rspi/rspi.h"
#include "deluge/drivers/uart/uart.h"
#include "deluge/util/cfunctions.h"
}

namespace deluge::firmware::rza1 {
namespace {

constexpr uint8_t kPicOledSelect = 248u;
constexpr uint8_t kPicOledDeselect = 249u;
constexpr uint8_t kPicOledDcHigh = 251u;
constexpr uint8_t kCvDacCsPort = 6u;
constexpr uint8_t kCvDacCsPin = 1u;

OledSpiDmaController g_oledController{};

void oledDmaCompleteTrampoline(uint32_t /*intSense*/) {
	g_oledController.onOledDmaCompleteIsr();
}

void cvSpiCompleteTrampoline(uint32_t /*intSense*/) {
	g_oledController.onCvSpiCompleteIsr();
}

void writeOledCmdByte(uint8_t cmd) noexcept {
	R_RSPI_SendBasic8(SPI_CHANNEL_OLED_MAIN, static_cast<char>(cmd));
}

} // namespace

OledSpiDmaController& oledSpiController() noexcept {
	return g_oledController;
}

void OledSpiDmaController::initSpiAndDma() noexcept {
	setupAndEnableInterrupt(cvSpiCompleteTrampoline, INTC_ID_SPRI0 + SPI_CHANNEL_CV * 3, 5);

	DCTRLn(OLED_SPI_DMA_CHANNEL) = 0u;
	DMACn(OLED_SPI_DMA_CHANNEL).CHCFG_n = 0b00000000001000000000001001101000u | (OLED_SPI_DMA_CHANNEL & 7u);
	DMACn(OLED_SPI_DMA_CHANNEL).CHITVL_n = 0u;
	DMACn(OLED_SPI_DMA_CHANNEL).CHEXT_n = 0u;
	DMACn(OLED_SPI_DMA_CHANNEL).N0DA_n = reinterpret_cast<uint32_t>(&RSPI(SPI_CHANNEL_OLED_MAIN).SPDR.BYTE.LL);
	DMACn(OLED_SPI_DMA_CHANNEL).CHCTRL_n |= DMAC_CHCTRL_0S_SWRST | DMAC_CHCTRL_0S_CLRTC;
	DMACn(OLED_SPI_DMA_CHANNEL).N0DA_n = reinterpret_cast<uint32_t>(&RSPI(SPI_CHANNEL_OLED_MAIN).SPDR.BYTE.LL);

	const uint32_t dmarsTx = DMARS_FOR_RSPI_TX + (SPI_CHANNEL_OLED_MAIN << 2);
	setDMARS(OLED_SPI_DMA_CHANNEL, dmarsTx);
	setupAndEnableInterrupt(oledDmaCompleteTrampoline, DMA_INTERRUPT_0 + OLED_SPI_DMA_CHANNEL, 13);
}

void OledSpiDmaController::initDisplayRegisters() noexcept {
	// Official SSD1309 initialization sequence matching Deluge 4.1 OLED hardware.
	static constexpr uint8_t kInitPrefix[] = {
	    0xFDu, 0x12u, // Command lock off
	    0xAEu,        // Display off
	    0x81u, 0xFFu, // Contrast control
	    0xA4u,        // Entire display resume
	    0xA6u,        // Normal display
	    0x00u, 0x10u, // Column start address low/high
	    0x20u, 0x00u, // Horizontal addressing mode
	};
	for (uint8_t cmd : kInitPrefix) writeOledCmdByte(cmd);

#if OLED_MAIN_HEIGHT_PIXELS != 64
	writeOledCmdByte(0x22u);
	writeOledCmdByte(static_cast<uint8_t>((64u - OLED_MAIN_HEIGHT_PIXELS) >> 3));
	writeOledCmdByte(0x07u);
#endif

	static constexpr uint8_t kInitSuffix[] = {
	    0x40u,        // Display start line 0
	    0xA0u,        // Segment remap
	    0xA8u, 0x3Fu, // Multiplex ratio 64
	    0xC0u,        // COM output scan direction
	    0xD3u, 0x00u, // Display offset 0
	    0xDAu, 0x12u, // COM pins hardware config
	    0xD5u, 0xF0u, // Display clock divide / oscillator freq
	    0xD9u, 0xA2u, // Pre-charge period
	    0xDBu, 0x34u, // VCOMH deselect level
	    0xAFu,        // Display on
	};
	for (uint8_t cmd : kInitSuffix) writeOledCmdByte(cmd);

	R_RSPI_WaitEnd(SPI_CHANNEL_OLED_MAIN);
	bufferPICUart(kPicOledDcHigh);
	uartFlushIfNotSending(UART_ITEM_PIC);
}

bool OledSpiDmaController::isIdle() const noexcept {
	return phase_.load(std::memory_order_acquire) == OledBusPhase::Idle && !cvPending_.load(std::memory_order_acquire);
}

bool OledSpiDmaController::submitFrame(const uint8_t* frameData, std::size_t frameBytes) noexcept {
	if (frameData == nullptr || frameBytes == 0u) return false;
	ENTER_CRITICAL_SECTION();
	if (phase_.load(std::memory_order_relaxed) != OledBusPhase::Idle) {
		EXIT_CRITICAL_SECTION();
		return false;
	}
	activeFramePtr_ = frameData;
	activeFrameBytes_ = static_cast<uint32_t>(frameBytes);
	phase_.store(OledBusPhase::PendingSelect, std::memory_order_release);
	EXIT_CRITICAL_SECTION();
	return true;
}

void OledSpiDmaController::submitCvWord(uint32_t word) noexcept {
	ENTER_CRITICAL_SECTION();
	cvPendingWord_ = word;
	cvPending_.store(true, std::memory_order_release);
	if (phase_.load(std::memory_order_relaxed) == OledBusPhase::Idle) {
		(void)startPriorityCvIfPendingLocked();
	}
	EXIT_CRITICAL_SECTION();
}

void OledSpiDmaController::sendPicHandshakeByte(uint8_t msg, OledBusPhase waitingPhase) noexcept {
	phase_.store(waitingPhase, std::memory_order_release);
	handshakeTimeoutTick_ = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(50u));
	bufferPICUart(msg);
}

void OledSpiDmaController::startOledDmaTransfer() noexcept {
	const uint32_t dataAddr = reinterpret_cast<uint32_t>(activeFramePtr_);
	const uint32_t bytes = activeFrameBytes_;
	if (dataAddr == 0u || bytes == 0u) {
		phase_.store(OledBusPhase::PendingDeselect, std::memory_order_release);
		return;
	}

	RSPI(SPI_CHANNEL_OLED_MAIN).SPDCR = 0x20u;
	RSPI(SPI_CHANNEL_OLED_MAIN).SPCMD0 = 0b0000011100000010u;
	RSPI(SPI_CHANNEL_OLED_MAIN).SPBFCR.BYTE = 0b01100000u;

	DMACn(OLED_SPI_DMA_CHANNEL).N0TB_n = bytes;
	DMACn(OLED_SPI_DMA_CHANNEL).N0SA_n = dataAddr;
	invalidate_range_all_caches(dataAddr, dataAddr + bytes);

	dmaWatchdogArmed_ = true;
	dmaWatchdogDueTick_ = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(50u));
	phase_.store(OledBusPhase::DmaSending, std::memory_order_release);
	DMACn(OLED_SPI_DMA_CHANNEL).CHCTRL_n |= DMAC_CHCTRL_0S_CLRTC | DMAC_CHCTRL_0S_SETEN;
}

void OledSpiDmaController::completeDeselect() noexcept {
	ENTER_CRITICAL_SECTION();
	activeFramePtr_ = nullptr;
	activeFrameBytes_ = 0u;
	if (!startPriorityCvIfPendingLocked()) {
		phase_.store(OledBusPhase::Idle, std::memory_order_release);
	}
	EXIT_CRITICAL_SECTION();
}

void OledSpiDmaController::pollRoutine() noexcept {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	const OledBusPhase p = phase_.load(std::memory_order_acquire);

	if (p == OledBusPhase::PendingSelect) {
		sendPicHandshakeByte(kPicOledSelect, OledBusPhase::WaitingSelectAck);
		return;
	}
	if (p == OledBusPhase::PendingDeselect) {
		sendPicHandshakeByte(kPicOledDeselect, OledBusPhase::WaitingDeselectAck);
		return;
	}
	if (p == OledBusPhase::WaitingSelectAck || p == OledBusPhase::WaitingDeselectAck) {
		if (static_cast<int16_t>(now - handshakeTimeoutTick_) >= 0) {
			handshakeTimeoutTick_ = static_cast<uint16_t>(now + msToSlowTimerCount(50u));
			bufferPICUart(p == OledBusPhase::WaitingSelectAck ? kPicOledSelect : kPicOledDeselect);
		}
		return;
	}
	if (p == OledBusPhase::WaitingSelectDelay || p == OledBusPhase::WaitingDeselectDelay) {
		if (static_cast<int16_t>(now - settleDueTick_) >= 0) {
			if (p == OledBusPhase::WaitingSelectDelay) startOledDmaTransfer();
			else completeDeselect();
		}
		return;
	}
	if (p == OledBusPhase::DmaSending && dmaWatchdogArmed_ && static_cast<int16_t>(now - dmaWatchdogDueTick_) >= 0) {
		dmaWatchdogArmed_ = false;
		ENTER_CRITICAL_SECTION();
		if (phase_.load(std::memory_order_relaxed) == OledBusPhase::DmaSending) {
			DMACn(OLED_SPI_DMA_CHANNEL).CHCTRL_n |= DMAC_CHCTRL_0S_CLRTC;
			onOledDmaCompleteIsr();
		}
		EXIT_CRITICAL_SECTION();
	}
}

bool OledSpiDmaController::handlePicAckByte(uint8_t picByte) noexcept {
	const OledBusPhase p = phase_.load(std::memory_order_acquire);
	if (p == OledBusPhase::WaitingSelectAck && picByte == kPicOledSelect) {
		settleDueTick_ = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(3u));
		phase_.store(OledBusPhase::WaitingSelectDelay, std::memory_order_release);
		return true;
	}
	if (p == OledBusPhase::WaitingDeselectAck && picByte == kPicOledDeselect) {
		settleDueTick_ = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(3u));
		phase_.store(OledBusPhase::WaitingDeselectDelay, std::memory_order_release);
		return true;
	}
	return false;
}

void OledSpiDmaController::onOledDmaCompleteIsr() noexcept {
	dmaWatchdogArmed_ = false;
	phase_.store(OledBusPhase::PendingDeselect, std::memory_order_release);
}

void OledSpiDmaController::writeCvWordToSpi(uint32_t word) noexcept {
	setOutputState(kCvDacCsPort, kCvDacCsPin, false);
	RSPI(SPI_CHANNEL_OLED_MAIN).SPDCR = 0x60u;
	RSPI(SPI_CHANNEL_OLED_MAIN).SPCMD0 = 0b0000001100000010u;
	RSPI(SPI_CHANNEL_OLED_MAIN).SPBFCR.BYTE = 0b00110010u;
	RSPI(SPI_CHANNEL_OLED_MAIN).SPCR |= (1u << 7);
	RSPI(SPI_CHANNEL_CV).SPDR.LONG = word;
}

bool OledSpiDmaController::startPriorityCvIfPendingLocked() noexcept {
	if (!cvPending_.load(std::memory_order_relaxed)) return false;
	cvPending_.store(false, std::memory_order_relaxed);
	phase_.store(OledBusPhase::CvSending, std::memory_order_release);
	writeCvWordToSpi(cvPendingWord_);
	return true;
}

void OledSpiDmaController::onCvSpiCompleteIsr() noexcept {
	RSPI(SPI_CHANNEL_OLED_MAIN).SPCR &= ~(1u << 7);
	setOutputState(kCvDacCsPort, kCvDacCsPin, true);
	RSPI(SPI_CHANNEL_OLED_MAIN).SPBFCR.BYTE |= (1u << 6);

	if (startPriorityCvIfPendingLocked()) return;
	if (activeFramePtr_ != nullptr) {
		phase_.store(OledBusPhase::PendingSelect, std::memory_order_release);
	} else {
		phase_.store(OledBusPhase::Idle, std::memory_order_release);
	}
}

} // namespace deluge::firmware::rza1
