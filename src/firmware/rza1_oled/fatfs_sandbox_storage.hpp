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
#include "sd_safety.hpp"
#include <atomic>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

extern "C" {
#include "fatfs/ff.h"
}

namespace deluge::firmware::rza1 {

/**
 * Concrete RZ/A1L FatFs storage adapter strictly enforcing SdPathPolicy.
 *
 * Official directories (/SONGS, /SYNTHS, /KITS, /SAMPLES) are opened FA_READ ONLY.
 * All write operations are rejected unless SdPathPolicy::validateWrite approves a path
 * strictly inside /DELUGE_DDD/.
 */
class FatFsSandboxedStorageBackend final : public deluge::adapters::platform::PlatformStorageBackend {
public:
	FatFsSandboxedStorageBackend() = default;

	bool mount();
	void markEjected() noexcept { mounted_.store(false, std::memory_order_release); }
	[[nodiscard]] bool isMounted() const noexcept { return mounted_.load(std::memory_order_acquire); }

	[[nodiscard]] std::expected<std::string, std::string>
	readTextFile(std::string_view normalizedPath) const override;
	[[nodiscard]] std::expected<void, std::string>
	writeTextFile(std::string_view normalizedPath, std::string_view content) override;
	[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
	readBinaryFile(std::string_view normalizedPath) const override;
	[[nodiscard]] std::expected<void, std::string>
	writeBinaryFile(std::string_view normalizedPath, std::span<const std::uint8_t> bytes) override;

	[[nodiscard]] std::expected<std::vector<std::string>, std::string>
	listXmlFiles(std::string_view dirPath) const;

private:
	[[nodiscard]] bool ensureParentDirectories(std::string_view fatfsPath);
	[[nodiscard]] static std::string toFatFsPath(std::string_view canonicalPath);
	[[nodiscard]] static std::string formatFatFsError(FRESULT res);

	deluge::adapters::platform::SdPathPolicy policy_{*deluge::adapters::platform::SdPathPolicy::create()};
	mutable FATFS fs_{};
	mutable std::atomic<bool> mounted_{false};
};

} // namespace deluge::firmware::rza1
