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

#include "rza1_ssi_dma.hpp"
#include "rza1_dma_rspi.hpp"

extern "C" {
#include "RZA1/cpu_specific.h"
#include "RZA1/ssi/drv_ssif.h"
#include "RZA1/system/iodefines/cpg_iodefine.h"
#include "RZA1/system/iodefines/dmac_iodefine.h"
#include "RZA1/system/iodefines/ssif_iodefine.h"
#include "definitions.h"
}

namespace deluge::firmware::rza1 {
namespace {

alignas(CACHE_LINE_SIZE) int32_t g_ssiTxBuffer[SSI_TX_BUFFER_NUM_SAMPLES * NUM_MONO_OUTPUT_CHANNELS]{};
PLACE_SDRAM_DATA alignas(CACHE_LINE_SIZE) int32_t g_ssiRxBuffer[SSI_RX_BUFFER_NUM_SAMPLES * NUM_MONO_INPUT_CHANNELS]{};

alignas(CACHE_LINE_SIZE) const uint32_t kSsiTxLinkDesc[8] = {
	0b1101u,
	reinterpret_cast<uint32_t>(g_ssiTxBuffer),
	reinterpret_cast<uint32_t>(&SSIF(SSI_CHANNEL).SSIFTDR.LONG),
	sizeof(g_ssiTxBuffer),
	0b10000001001000100010001000101000u | DMA_LVL_FOR_SSI | (SSI_TX_DMA_CHANNEL & 7u),
	0u,
	0u,
	reinterpret_cast<uint32_t>(kSsiTxLinkDesc),
};

alignas(CACHE_LINE_SIZE) const uint32_t kSsiRxLinkDesc[8] = {
	0b1101u,
	reinterpret_cast<uint32_t>(&SSIF(SSI_CHANNEL).SSIFRDR.LONG),
	reinterpret_cast<uint32_t>(g_ssiRxBuffer),
	sizeof(g_ssiRxBuffer),
	0b10000001000100100010001000100000u | DMA_LVL_FOR_SSI | (SSI_RX_DMA_CHANNEL & 7u),
	0u,
	0u,
	reinterpret_cast<uint32_t>(kSsiRxLinkDesc),
};

SsiAudioDmaHal g_ssiAudioHal{};

} // namespace

SsiAudioDmaHal& ssiAudioHal() noexcept {
	return g_ssiAudioHal;
}

void SsiAudioDmaHal::initAndStart() noexcept {
	for (int32_t* p = txStartUncached(); p < txEndUncached(); ++p) {
		*p = 0;
	}
	for (int32_t* p = const_cast<int32_t*>(rxStartUncached()); p < rxEndUncached(); ++p) {
		*p = 0;
	}

	const uint8_t swrstBit = static_cast<uint8_t>(1u << (6u - SSI_CHANNEL));
	CPG.SWRSTCR1 |= swrstBit;
	volatile uint8_t dummy = CPG.SWRSTCR1;
	(void)dummy;
	CPG.SWRSTCR1 &= static_cast<uint8_t>(~swrstBit);
	dummy = CPG.SWRSTCR1;
	(void)dummy;

	*ssif[SSI_CHANNEL].ssitdmr = 0u;
	*ssif[SSI_CHANNEL].ssicr = SSI_SSICR0_USER_INIT_VALUE;
	*ssif[SSI_CHANNEL].ssifcr = SSI_SSIFCR_BASE_INIT_VALUE;

	initDmaWithLinkDescriptor(SSI_TX_DMA_CHANNEL, kSsiTxLinkDesc, DMARS_FOR_SSI0_TX + SSI_CHANNEL * 4u);
	initDmaWithLinkDescriptor(SSI_RX_DMA_CHANNEL, kSsiRxLinkDesc, DMARS_FOR_SSI0_RX + SSI_CHANNEL * 4u);
	startDmaChannel(SSI_TX_DMA_CHANNEL);
	startDmaChannel(SSI_RX_DMA_CHANNEL);

	*ssif[SSI_CHANNEL].ssifcr &= ~(1u << 1); // Release TX FIFO reset
	*ssif[SSI_CHANNEL].ssifcr |= (1u << 3);  // Enable TX empty DMA request
	*ssif[SSI_CHANNEL].ssifcr &= ~(1u << 0); // Release RX FIFO reset
	*ssif[SSI_CHANNEL].ssifcr |= (1u << 2);  // Enable RX full DMA request
	*ssif[SSI_CHANNEL].ssicr |= 0b11u;       // Enable TX & RX (TEN | REN)
}

int32_t* SsiAudioDmaHal::txStartUncached() const noexcept {
	return reinterpret_cast<int32_t*>(reinterpret_cast<uint32_t>(&g_ssiTxBuffer[0]) + UNCACHED_MIRROR_OFFSET);
}

int32_t* SsiAudioDmaHal::txEndUncached() const noexcept {
	return reinterpret_cast<int32_t*>(
		reinterpret_cast<uint32_t>(&g_ssiTxBuffer[SSI_TX_BUFFER_NUM_SAMPLES * NUM_MONO_OUTPUT_CHANNELS])
		+ UNCACHED_MIRROR_OFFSET);
}

int32_t* SsiAudioDmaHal::txCurrentDmaUncached() const noexcept {
	constexpr uint32_t kFrameAlignMask = ~static_cast<uint32_t>((NUM_MONO_OUTPUT_CHANNELS * 4u) - 1u);
	return reinterpret_cast<int32_t*>((DMACn(SSI_TX_DMA_CHANNEL).CRSA_n & kFrameAlignMask) + UNCACHED_MIRROR_OFFSET);
}

std::size_t SsiAudioDmaHal::txBufferFrames() const noexcept {
	return static_cast<std::size_t>(SSI_TX_BUFFER_NUM_SAMPLES);
}

const int32_t* SsiAudioDmaHal::rxStartUncached() const noexcept {
	return reinterpret_cast<const int32_t*>(reinterpret_cast<uint32_t>(&g_ssiRxBuffer[0]) + UNCACHED_MIRROR_OFFSET);
}

const int32_t* SsiAudioDmaHal::rxEndUncached() const noexcept {
	return reinterpret_cast<const int32_t*>(
		reinterpret_cast<uint32_t>(&g_ssiRxBuffer[SSI_RX_BUFFER_NUM_SAMPLES * NUM_MONO_INPUT_CHANNELS])
		+ UNCACHED_MIRROR_OFFSET);
}

const int32_t* SsiAudioDmaHal::rxCurrentDmaUncached() const noexcept {
	constexpr uint32_t kFrameAlignMask = ~static_cast<uint32_t>((NUM_MONO_INPUT_CHANNELS * 4u) - 1u);
	return reinterpret_cast<const int32_t*>(
		(DMACn(SSI_RX_DMA_CHANNEL).CRDA_n & kFrameAlignMask) + UNCACHED_MIRROR_OFFSET);
}

std::size_t SsiAudioDmaHal::rxBufferFrames() const noexcept {
	return static_cast<std::size_t>(SSI_RX_BUFFER_NUM_SAMPLES);
}

} // namespace deluge::firmware::rza1
