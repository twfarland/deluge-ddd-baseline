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

#include "fatfs_sandbox_storage.hpp"

#include <algorithm>
#include <cctype>

namespace deluge::firmware::rza1 {

namespace {

constexpr std::size_t kMaxReadFileBytes = 8u * 1024u * 1024u;
constexpr std::size_t kIoChunkBytes = 4096u;

bool hasXmlSuffix(std::string_view name) noexcept {
	if (name.size() < 4u) {
		return false;
	}
	const std::size_t n = name.size();
	return name[n - 4u] == '.'
	    && std::toupper(static_cast<unsigned char>(name[n - 3u])) == 'X'
	    && std::toupper(static_cast<unsigned char>(name[n - 2u])) == 'M'
	    && std::toupper(static_cast<unsigned char>(name[n - 1u])) == 'L';
}

} // namespace

bool FatFsSandboxedStorageBackend::mount() {
	if (mounted_.load(std::memory_order_acquire)) {
		return true;
	}
	FRESULT res = f_mount(&fs_, "", 1);
	const bool ok = (res == FR_OK);
	mounted_.store(ok, std::memory_order_release);
	return ok;
}

std::string FatFsSandboxedStorageBackend::toFatFsPath(std::string_view canonicalPath) {
	if (!canonicalPath.empty() && canonicalPath.front() == '/') {
		canonicalPath.remove_prefix(1);
	}
	return std::string(canonicalPath);
}

std::string FatFsSandboxedStorageBackend::formatFatFsError(FRESULT res) {
	return "fatfs_error_" + std::to_string(static_cast<int>(res));
}

bool FatFsSandboxedStorageBackend::ensureParentDirectories(std::string_view fatfsPath) {
	std::size_t slash = 0;
	while ((slash = fatfsPath.find('/', slash)) != std::string_view::npos) {
		std::string dir(fatfsPath.substr(0, slash));
		if (!dir.empty()) {
			FRESULT r = f_mkdir(dir.c_str());
			if (r != FR_OK && r != FR_EXIST) {
				return false;
			}
		}
		++slash;
	}
	return true;
}

std::expected<std::string, std::string>
FatFsSandboxedStorageBackend::readTextFile(std::string_view normalizedPath) const {
	auto bytes = readBinaryFile(normalizedPath);
	if (!bytes) {
		return std::unexpected(bytes.error());
	}
	return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

std::expected<std::vector<std::uint8_t>, std::string>
FatFsSandboxedStorageBackend::readBinaryFile(std::string_view normalizedPath) const {
	auto validated = policy_.validateRead(normalizedPath);
	if (!validated) {
		return std::unexpected("sd_policy_read_denied");
	}
	if (!mounted_.load(std::memory_order_acquire)) {
		FRESULT mres = f_mount(&fs_, "", 1);
		const bool ok = (mres == FR_OK);
		mounted_.store(ok, std::memory_order_release);
		if (!ok) {
			return std::unexpected(formatFatFsError(mres));
		}
	}

	std::string fatPath = toFatFsPath(*validated);
	FIL file{};
	FRESULT openRes = f_open(&file, fatPath.c_str(), FA_READ);
	if (openRes != FR_OK) {
		return std::unexpected(formatFatFsError(openRes));
	}

	FSIZE_t size = f_size(&file);
	if (size > kMaxReadFileBytes) {
		f_close(&file);
		return std::unexpected("file_too_large");
	}

	std::vector<std::uint8_t> out(static_cast<std::size_t>(size), 0u);
	std::size_t offset = 0;
	while (offset < out.size()) {
		UINT toRead = static_cast<UINT>(std::min<std::size_t>(kIoChunkBytes, out.size() - offset));
		UINT got = 0;
		FRESULT r = f_read(&file, out.data() + offset, toRead, &got);
		if (r != FR_OK) {
			f_close(&file);
			return std::unexpected(formatFatFsError(r));
		}
		if (got == 0u) {
			break;
		}
		offset += got;
	}
	f_close(&file);
	out.resize(offset);
	return out;
}

std::expected<void, std::string>
FatFsSandboxedStorageBackend::writeTextFile(std::string_view normalizedPath, std::string_view content) {
	return writeBinaryFile(
	    normalizedPath,
	    std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(content.data()), content.size()));
}

std::expected<void, std::string>
FatFsSandboxedStorageBackend::writeBinaryFile(std::string_view normalizedPath,
                                              std::span<const std::uint8_t> bytes) {
	auto validated = policy_.validateWrite(normalizedPath);
	if (!validated) {
		return std::unexpected("sd_policy_write_denied");
	}
	if (!mounted_.load(std::memory_order_acquire) && !mount()) {
		return std::unexpected("sd_not_mounted");
	}
	std::string fatPath = toFatFsPath(*validated);
	if (!ensureParentDirectories(fatPath)) {
		return std::unexpected("mkdir_failed");
	}

	FIL file{};
	FRESULT openRes = f_open(&file, fatPath.c_str(), FA_CREATE_ALWAYS | FA_WRITE);
	if (openRes != FR_OK) {
		return std::unexpected(formatFatFsError(openRes));
	}
	std::size_t offset = 0;
	while (offset < bytes.size()) {
		UINT toWrite = static_cast<UINT>(std::min<std::size_t>(kIoChunkBytes, bytes.size() - offset));
		UINT wrote = 0;
		FRESULT w = f_write(&file, bytes.data() + offset, toWrite, &wrote);
		if (w != FR_OK || wrote != toWrite) {
			f_close(&file);
			return std::unexpected("write_failed");
		}
		offset += wrote;
	}
	f_sync(&file);
	f_close(&file);
	return {};
}

std::expected<std::vector<std::string>, std::string>
FatFsSandboxedStorageBackend::listXmlFiles(std::string_view dirPath) const {
	auto validated = policy_.validateRead(dirPath);
	if (!validated) {
		return std::unexpected("sd_policy_list_denied");
	}
	if (!mounted_.load(std::memory_order_acquire)) {
		FRESULT mres = f_mount(&fs_, "", 1);
		const bool ok = (mres == FR_OK);
		mounted_.store(ok, std::memory_order_release);
		if (!ok) {
			return std::unexpected(formatFatFsError(mres));
		}
	}
	std::string fatPath = toFatFsPath(*validated);
	DIR dir{};
	FRESULT openRes = f_opendir(&dir, fatPath.c_str());
	if (openRes != FR_OK) {
		return std::unexpected(formatFatFsError(openRes));
	}
	std::vector<std::string> entries;
	FILINFO info{};
	while (true) {
		FRESULT r = f_readdir(&dir, &info);
		if (r != FR_OK || info.fname[0] == '\0') {
			break;
		}
		if ((info.fattrib & AM_DIR) == 0u && info.fname[0] != '.' && hasXmlSuffix(info.fname)) {
			entries.emplace_back(info.fname);
		}
	}
	f_closedir(&dir);
	std::sort(entries.begin(), entries.end());
	return entries;
}

} // namespace deluge::firmware::rza1
