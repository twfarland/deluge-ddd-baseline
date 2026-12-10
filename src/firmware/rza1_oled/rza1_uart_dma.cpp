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

#include "rza1_uart_dma.hpp"
#include "rza1_dma_rspi.hpp"
#include <cmath>

extern "C" {
#include "OSLikeStuff/timers_interrupts/timers_interrupts.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/intc/devdrv_intc.h"
#include "RZA1/system/iobitmasks/scif_iobitmask.h"
#include "RZA1/system/iodefines/cpg_iodefine.h"
#include "RZA1/system/iodefines/dmac_iodefine.h"
#include "RZA1/system/iodefines/scif_iodefine.h"
#include "RZA1/system/rza_io_regrw.h"
#include "definitions.h"
}

namespace deluge::firmware::rza1 {
namespace {

constexpr uint32_t kDmaScifTxConfig = 0b00000000001000000000000001101000u | DMA_AM_FOR_SCIF;

alignas(CACHE_LINE_SIZE) uint8_t g_picTxBuf[PIC_TX_BUFFER_SIZE]{};
alignas(CACHE_LINE_SIZE) uint8_t g_midiTxBuf[MIDI_TX_BUFFER_SIZE]{};
alignas(CACHE_LINE_SIZE) uint8_t g_picRxBuf[PIC_RX_BUFFER_SIZE]{};
alignas(CACHE_LINE_SIZE) uint8_t g_midiRxBuf[MIDI_RX_BUFFER_SIZE]{};

struct PortHardwareSpec final {
	uint8_t scifChannel;
	uint8_t txDmaChannel;
	uint8_t rxDmaChannel;
	uint8_t txIrqPriority;
	uint8_t* txBuf;
	uint16_t txSize;
	uint8_t* rxBuf;
	uint16_t rxSize;
};

constexpr PortHardwareSpec kPortSpecs[2] = {
	{UART_CHANNEL_PIC, PIC_TX_DMA_CHANNEL, PIC_RX_DMA_CHANNEL, 5u,
	 g_picTxBuf, PIC_TX_BUFFER_SIZE, g_picRxBuf, PIC_RX_BUFFER_SIZE},
	{UART_CHANNEL_MIDI, MIDI_TX_DMA_CHANNEL, MIDI_RX_DMA_CHANNEL, 13u,
	 g_midiTxBuf, MIDI_TX_BUFFER_SIZE, g_midiRxBuf, MIDI_RX_BUFFER_SIZE},
};

alignas(CACHE_LINE_SIZE) const uint32_t kPicRxLinkDesc[8] = {
	0b1101u,
	reinterpret_cast<uint32_t>(&SCIFA(UART_CHANNEL_PIC).SCFRDR),
	reinterpret_cast<uint32_t>(g_picRxBuf),
	PIC_RX_BUFFER_SIZE,
	0b10000001000100000000000001100000u | DMA_AM_FOR_SCIF | (PIC_RX_DMA_CHANNEL & 7u),
	0u,
	0u,
	reinterpret_cast<uint32_t>(kPicRxLinkDesc),
};

alignas(CACHE_LINE_SIZE) const uint32_t kMidiRxLinkDesc[8] = {
	0b1101u,
	reinterpret_cast<uint32_t>(&SCIFA(UART_CHANNEL_MIDI).SCFRDR),
	reinterpret_cast<uint32_t>(g_midiRxBuf),
	MIDI_RX_BUFFER_SIZE,
	0b10000001000100000000000001100000u | DMA_AM_FOR_SCIF | (MIDI_RX_DMA_CHANNEL & 7u),
	0u,
	0u,
	reinterpret_cast<uint32_t>(kMidiRxLinkDesc),
};

const uint32_t* const kRxLinkDescs[2] = {kPicRxLinkDesc, kMidiRxLinkDesc};

ScifUartDmaController g_uartDma{};

void picTxIsr(uint32_t /*intSense*/) {
	g_uartDma.onTxDmaCompleteIsr(UartPort::Pic);
}

void midiTxIsr(uint32_t /*intSense*/) {
	g_uartDma.onTxDmaCompleteIsr(UartPort::Midi);
}

void (*const kTxIsrs[2])(uint32_t) = {picTxIsr, midiTxIsr};

} // namespace

ScifUartDmaController& uartDma() noexcept {
	return g_uartDma;
}

void ScifUartDmaController::initPeripheral(UartPort port, uint32_t baudRate) noexcept {
	const uint8_t ch = kPortSpecs[static_cast<std::size_t>(port)].scifChannel;
	volatile uint8_t dummy = CPG.STBCR4;
	(void)dummy;

	SCIFA(ch).SCSCR = 0x0000u;
	RZA_IO_RegWrite_16(const_cast<uint16_t*>(&SCIFA(ch).SCFCR), 1u, SCIF2_SCFCR_TFRST_SHIFT, SCIF2_SCFCR_TFRST);
	RZA_IO_RegWrite_16(const_cast<uint16_t*>(&SCIFA(ch).SCFCR), 1u, SCIF2_SCFCR_RFRST_SHIFT, SCIF2_SCFCR_RFRST);
	SCIFA(ch).SCFSR &= 0xFF6Eu;
	RZA_IO_RegWrite_16(const_cast<uint16_t*>(&SCIFA(ch).SCLSR), 0u, SCIF2_SCLSR_ORER_SHIFT, SCIF2_SCLSR_ORER);
	RZA_IO_RegWrite_16(const_cast<uint16_t*>(&SCIFA(ch).SCSCR), 0u, SCIF2_SCSCR_CKE_SHIFT, SCIF2_SCSCR_CKE);

	SCIFA(ch).SCSMR = 0u;           // 8N1, CKS/1
	SCIFA(ch).SCEMR = 0b10000000u;  // Double-speed baud generator (BGDM=1)
	setBaudRate(port, baudRate);

	SCIFA(ch).SCFCR = 0x0030u;
	SCIFA(ch).SCFCR = 0x0000u;
	SCIFA(ch).SCSPTR |= 0x0003u;
}

void ScifUartDmaController::setBaudRate(UartPort port, uint32_t baudRate) noexcept {
	const uint8_t ch = kPortSpecs[static_cast<std::size_t>(port)].scifChannel;
	const float raw = (static_cast<float>(XTAL_SPEED_MHZ * 5u) / static_cast<float>(16u * baudRate)) - 1.0f;
	SCIFA(ch).SCBRR = static_cast<uint8_t>(std::lround(raw));
}

void ScifUartDmaController::initDmaChannels() noexcept {
	for (std::size_t idx = 0; idx < 2u; ++idx) {
		const auto& spec = kPortSpecs[idx];
		auto& st = ports_[idx];
		st.txWritePos.store(0u, std::memory_order_relaxed);
		st.txReadPos.store(0u, std::memory_order_relaxed);
		st.txReadPosAfterTransfer = 0u;
		st.txSending.store(false, std::memory_order_relaxed);
		st.pendingFollowUp = false;
		st.rxReadOffset = 0u;

		DCTRLn(spec.txDmaChannel) = 0u;
		const uint32_t dstReg = reinterpret_cast<uint32_t>(&SCIFA(spec.scifChannel).FTDR.BYTE);
		DMACn(spec.txDmaChannel).N0DA_n = dstReg;
		DMACn(spec.txDmaChannel).N1SA_n = reinterpret_cast<uint32_t>(spec.txBuf);
		DMACn(spec.txDmaChannel).N1DA_n = dstReg;
		DMACn(spec.txDmaChannel).CHCFG_n = kDmaScifTxConfig | (spec.txDmaChannel & 7u);
		configureDmaResource(spec.txDmaChannel, DMARS_FOR_SCIF0_TX + (static_cast<uint32_t>(spec.scifChannel) << 2));
		DMACn(spec.txDmaChannel).CHITVL_n = 0u;
		DMACn(spec.txDmaChannel).CHEXT_n = 0u;
		DMACn(spec.txDmaChannel).CHCTRL_n |= DMAC_CHCTRL_0S_SWRST | DMAC_CHCTRL_0S_CLRTC;
		setupAndEnableInterrupt(kTxIsrs[idx], DMA_INTERRUPT_0 + spec.txDmaChannel, spec.txIrqPriority);

		const uint32_t dmarsRx = DMARS_FOR_SCIF0_RX + (static_cast<uint32_t>(spec.scifChannel) << 2);
		initDmaWithLinkDescriptor(spec.rxDmaChannel, kRxLinkDescs[idx], dmarsRx);
		startDmaChannel(spec.rxDmaChannel);

		SCIFA(spec.scifChannel).SCSCR = 0x00F0u;
	}
}

void ScifUartDmaController::enqueueTxByte(UartPort port, uint8_t byte) noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	auto& st = ports_[idx];
	const uint16_t mask = static_cast<uint16_t>(spec.txSize - 1u);
	const uint16_t wp = st.txWritePos.load(std::memory_order_relaxed);
	const uint16_t nextWp = static_cast<uint16_t>((wp + 1u) & mask);
	if (nextWp == st.txReadPos.load(std::memory_order_acquire)) return;
	volatile uint8_t* const uncachedDst = reinterpret_cast<volatile uint8_t*>(
		reinterpret_cast<uint32_t>(spec.txBuf) + UNCACHED_MIRROR_OFFSET + wp);
	*uncachedDst = byte;
	st.txWritePos.store(nextWp, std::memory_order_release);
}

bool ScifUartDmaController::armNextTxTransferLocked(UartPort port) noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	auto& st = ports_[idx];
	const uint16_t mask = static_cast<uint16_t>(spec.txSize - 1u);
	const uint16_t wp = st.txWritePos.load(std::memory_order_acquire);
	const int32_t signedDiff = static_cast<int32_t>(wp) - static_cast<int32_t>(st.txReadPosAfterTransfer);
	if (signedDiff == 0) return false;

	const uint16_t fullNum = static_cast<uint16_t>(signedDiff & mask);
	uint16_t firstChunk = fullNum;
	uint32_t cfg = kDmaScifTxConfig;
	if (signedDiff < 0) {
		firstChunk = static_cast<uint16_t>(spec.txSize - st.txReadPosAfterTransfer);
		const uint16_t wrappedNum = static_cast<uint16_t>(fullNum - firstChunk);
		if (wrappedNum > 0u) {
			DMACn(spec.txDmaChannel).N1TB_n = wrappedNum;
			cfg |= DMAC_CHCFG_0S_REN | DMAC_CHCFG_0S_RSW | DMAC_CHCFG_0S_DEM;
		}
	}
	DMACn(spec.txDmaChannel).CHCFG_n = cfg | (spec.txDmaChannel & 7u);
	const uint16_t startPos = st.txReadPosAfterTransfer;
	st.txReadPosAfterTransfer = static_cast<uint16_t>((startPos + fullNum) & mask);
	st.pendingFollowUp = false;

	DMACn(spec.txDmaChannel).N0TB_n = firstChunk;
	DMACn(spec.txDmaChannel).N0SA_n = reinterpret_cast<uint32_t>(&spec.txBuf[startPos]);
	return true;
}

void ScifUartDmaController::flushTxIfIdle(UartPort port) noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	auto& st = ports_[idx];
	ENTER_CRITICAL_SECTION();
	if (!st.txSending.load(std::memory_order_relaxed)) {
		if (armNextTxTransferLocked(port)) {
			st.txSending.store(true, std::memory_order_release);
			DMACn(spec.txDmaChannel).CHCTRL_n |= DMAC_CHCTRL_0S_CLRTC | DMAC_CHCTRL_0S_SETEN;
		}
	} else {
		st.pendingFollowUp = true;
	}
	EXIT_CRITICAL_SECTION();
}

void ScifUartDmaController::waitTxIdle(UartPort port) const noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& st = ports_[idx];
	while (st.txSending.load(std::memory_order_acquire)
	       || st.txWritePos.load(std::memory_order_acquire) != st.txReadPos.load(std::memory_order_acquire)) {
		__asm__ volatile("nop");
	}
}

std::size_t ScifUartDmaController::txFreeSpace(UartPort port) const noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	const auto& st = ports_[idx];
	const uint16_t mask = static_cast<uint16_t>(spec.txSize - 1u);
	const uint16_t used = static_cast<uint16_t>(
		(st.txWritePos.load(std::memory_order_acquire) - st.txReadPos.load(std::memory_order_acquire)) & mask);
	return static_cast<std::size_t>(spec.txSize - 1u - used);
}

bool ScifUartDmaController::popRxByte(UartPort port, uint8_t& out) noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	auto& st = ports_[idx];
	const uint32_t dmaWriteAddr = DMACn(spec.rxDmaChannel).CRDA_n;
	const uint32_t rxBase = reinterpret_cast<uint32_t>(spec.rxBuf);
	const uint16_t mask = static_cast<uint16_t>(spec.rxSize - 1u);
	const uint16_t dmaOffset = static_cast<uint16_t>((dmaWriteAddr - rxBase) & mask);
	if (dmaOffset == st.rxReadOffset) return false;

	const volatile uint8_t* const uncachedSrc =
		reinterpret_cast<const volatile uint8_t*>(rxBase + UNCACHED_MIRROR_OFFSET + st.rxReadOffset);
	out = *uncachedSrc;
	st.rxReadOffset = static_cast<uint16_t>((st.rxReadOffset + 1u) & mask);
	return true;
}

void ScifUartDmaController::onTxDmaCompleteIsr(UartPort port) noexcept {
	const std::size_t idx = static_cast<std::size_t>(port);
	const auto& spec = kPortSpecs[idx];
	auto& st = ports_[idx];
	st.txReadPos.store(st.txReadPosAfterTransfer, std::memory_order_release);

	if (port == UartPort::Pic || st.pendingFollowUp) {
		st.pendingFollowUp = false;
		if (armNextTxTransferLocked(port)) {
			DMACn(spec.txDmaChannel).CHCTRL_n = DMAC_CHCTRL_0S_CLRTC | DMAC_CHCTRL_0S_SETEN | DMAC_CHCTRL_0S_CLREND;
			return;
		}
	}
	st.txSending.store(false, std::memory_order_release);
}

} // namespace deluge::firmware::rza1
