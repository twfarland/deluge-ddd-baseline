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

#include <cstddef>
#include <cstdint>

namespace deluge::firmware::rza1 {

// Clean full-duplex RZ/A1L SSI0 I2S DMA HAL (stereo Q31 TX output + stereo Q31 RX input capture).
// Replaces legacy src/deluge/drivers/ssi/ssi.c and src/RZA1/ssi/ssi.c with zero compiler warnings.
class SsiAudioDmaHal final {
public:
	void initAndStart() noexcept;

	[[nodiscard]] int32_t* txStartUncached() const noexcept;
	[[nodiscard]] int32_t* txEndUncached() const noexcept;
	[[nodiscard]] int32_t* txCurrentDmaUncached() const noexcept;
	[[nodiscard]] std::size_t txBufferFrames() const noexcept;

	[[nodiscard]] const int32_t* rxStartUncached() const noexcept;
	[[nodiscard]] const int32_t* rxEndUncached() const noexcept;
	[[nodiscard]] const int32_t* rxCurrentDmaUncached() const noexcept;
	[[nodiscard]] std::size_t rxBufferFrames() const noexcept;
};

SsiAudioDmaHal& ssiAudioHal() noexcept;

} // namespace deluge::firmware::rza1
