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

#include <cstdint>

extern "C" {
#include "RZA1/system/iobitmasks/rspi_iobitmask.h"
#include "RZA1/system/iodefines/dmac_iodefine.h"
#include "RZA1/system/iodefines/rspi_iodefine.h"
#include "RZA1/system/rza_io_regrw.h"
#include "deluge/drivers/dmac/dmac.h"
}

namespace deluge::firmware::rza1 {

// Clean zero-warning C++23 replacements for legacy deluge/drivers/dmac/dmac.c & rspi/rspi.c.
inline void configureDmaResource(int32_t dmaChannel, uint32_t dmarsValue) noexcept {
	uint32_t mask = 0xFFFF0000u;
	if ((dmaChannel & 1) != 0) {
		dmarsValue <<= 16;
		mask >>= 16;
	}
	volatile uint32_t* const dmarsAddr = DMARSnAddress(dmaChannel);
	*dmarsAddr = (*dmarsAddr & mask) | dmarsValue;
}

inline void initDmaWithLinkDescriptor(
	int32_t dmaChannel, const uint32_t* linkDescriptor, uint32_t dmarsValue) noexcept {
	DCTRLn(dmaChannel) = 0u;
	DMACn(dmaChannel).CHCFG_n = linkDescriptor[4];
	configureDmaResource(dmaChannel, dmarsValue);
	DMACn(dmaChannel).NXLA_n = reinterpret_cast<uint32_t>(linkDescriptor);
}

inline void startDmaChannel(uint32_t dmaChannel) noexcept {
	DMACn(dmaChannel).CHCTRL_n |= DMAC_CHCTRL_0S_SWRST;
	DMACn(dmaChannel).CHCTRL_n |= DMAC_CHCTRL_0S_SETEN;
}

inline void rspiSendByteBlocking(uint8_t channel, uint8_t data) noexcept {
	while (RZA_IO_RegRead_8(
	           const_cast<volatile uint8_t*>(&RSPI(channel).SPSR.BYTE),
	           RSPI_SPSR_SPTEF_SHIFT, RSPI_SPSR_SPTEF) == 0u) {
	}
	RSPI(channel).SPBFCR.BYTE |= 0b01000000u;
	RSPI(channel).SPDR.BYTE.LL = data;
}

inline void rspiWaitTransferEnd(uint8_t channel) noexcept {
	while (RSPI(channel).SPSR.BIT.TEND == 0u) {
	}
}

} // namespace deluge::firmware::rza1
