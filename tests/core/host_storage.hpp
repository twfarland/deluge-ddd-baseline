// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "platform_shell.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace deluge::host {

// Host PC filesystem backend implementing PlatformStorageBackend with FAT32-like
// case-insensitive lookup and hard SdPathPolicy write enforcement inside /DELUGE_DDD/.
class HostDirectoryStorageBackend final : public adapters::platform::PlatformStorageBackend {
public:
    explicit HostDirectoryStorageBackend(
        std::filesystem::path sdRoot,
        adapters::platform::SdPathPolicy policy = *adapters::platform::SdPathPolicy::create())
        : sdRoot_(std::filesystem::weakly_canonical(std::move(sdRoot))),
          policy_(std::move(policy)) {}

    std::expected<std::string, std::string> readTextFile(std::string_view normalizedPath) const override {
        auto safe = policy_.validateRead(normalizedPath);
        if (!safe) return std::unexpected("SD read policy rejected path");
        auto resolved = resolveExistingCaseInsensitive(*safe);
        if (!resolved) return std::unexpected("File not found: " + *safe);
        std::ifstream ifs(*resolved, std::ios::binary);
        if (!ifs) return std::unexpected("Failed to open file for read");
        return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    }

    std::expected<void, std::string> writeTextFile(std::string_view normalizedPath, std::string_view content) override {
        auto safe = policy_.validateWrite(normalizedPath);
        if (!safe) return std::unexpected("SD write policy rejected path outside sandbox");
        auto target = mapToHostPath(*safe);
        if (!target) return std::unexpected("Refused host path outside SD root");
        std::error_code ec;
        std::filesystem::create_directories(target->parent_path(), ec);
        if (ec) return std::unexpected("Failed to create sandbox parent directory");
        std::ofstream ofs(*target, std::ios::binary | std::ios::trunc);
        if (!ofs) return std::unexpected("Failed to open sandbox file for write");
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs) return std::unexpected("Write failed");
        return {};
    }

    std::expected<std::vector<std::uint8_t>, std::string> readBinaryFile(std::string_view normalizedPath) const override {
        auto safe = policy_.validateRead(normalizedPath);
        if (!safe) return std::unexpected("SD read policy rejected path");
        auto resolved = resolveExistingCaseInsensitive(*safe);
        if (!resolved) return std::unexpected("Binary file not found: " + *safe);
        std::ifstream ifs(*resolved, std::ios::binary);
        if (!ifs) return std::unexpected("Failed to open binary file");
        std::vector<std::uint8_t> bytes(
            (std::istreambuf_iterator<char>(ifs)),
            std::istreambuf_iterator<char>());
        return bytes;
    }

    std::expected<void, std::string> writeBinaryFile(
        std::string_view normalizedPath, std::span<const std::uint8_t> bytes) override {
        auto safe = policy_.validateWrite(normalizedPath);
        if (!safe) return std::unexpected("SD write policy rejected binary path outside sandbox");
        auto target = mapToHostPath(*safe);
        if (!target) return std::unexpected("Refused host path outside SD root");
        std::error_code ec;
        std::filesystem::create_directories(target->parent_path(), ec);
        if (ec) return std::unexpected("Failed to create sandbox parent directory");
        std::ofstream ofs(*target, std::ios::binary | std::ios::trunc);
        if (!ofs) return std::unexpected("Failed to open sandbox binary file");
        ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!ofs) return std::unexpected("Binary write failed");
        return {};
    }

    std::vector<std::string> listSongs() const {
        std::vector<std::string> songs;
        auto songsDir = resolveExistingCaseInsensitive("/SONGS");
        if (!songsDir || !std::filesystem::is_directory(*songsDir)) return songs;
        std::error_code ec;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(*songsDir, ec)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            if (ext == ".XML") {
                auto rel = std::filesystem::relative(entry.path(), sdRoot_, ec).generic_string();
                if (!ec && !rel.empty()) songs.push_back("/" + rel);
            }
        }
        std::sort(songs.begin(), songs.end());
        return songs;
    }

private:
    static bool eqIcase(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (std::toupper(static_cast<unsigned char>(a[i])) !=
                std::toupper(static_cast<unsigned char>(b[i]))) {
                return false;
            }
        }
        return true;
    }

    std::optional<std::filesystem::path> mapToHostPath(std::string_view norm) const {
        std::string_view rel = norm;
        if (!rel.empty() && rel.front() == '/') rel.remove_prefix(1);
        std::filesystem::path candidate = std::filesystem::weakly_canonical(sdRoot_ / std::filesystem::path(rel));
        // Ensure candidate stays strictly inside sdRoot_.
        const auto rootStr = sdRoot_.generic_string();
        const auto candStr = candidate.generic_string();
        if (candStr.size() < rootStr.size() || candStr.compare(0, rootStr.size(), rootStr) != 0) {
            return std::nullopt;
        }
        if (candStr.size() > rootStr.size() && candStr[rootStr.size()] != '/') {
            return std::nullopt;
        }
        return candidate;
    }

    std::optional<std::filesystem::path> resolveExistingCaseInsensitive(std::string_view norm) const {
        std::filesystem::path cur = sdRoot_;
        std::size_t i = 0;
        while (i < norm.size()) {
            while (i < norm.size() && norm[i] == '/') ++i;
            if (i >= norm.size()) break;
            const std::size_t start = i;
            while (i < norm.size() && norm[i] != '/') ++i;
            const std::string_view seg = norm.substr(start, i - start);
            std::filesystem::path direct = cur / std::filesystem::path(seg);
            std::error_code ec;
            if (std::filesystem::exists(direct, ec)) {
                cur = direct;
                continue;
            }
            bool matched = false;
            if (std::filesystem::is_directory(cur, ec)) {
                for (const auto& entry : std::filesystem::directory_iterator(cur, ec)) {
                    if (eqIcase(entry.path().filename().string(), seg)) {
                        cur = entry.path();
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched) return std::nullopt;
        }
        std::error_code ec;
        if (!std::filesystem::exists(cur, ec)) return std::nullopt;
        return cur;
    }

    std::filesystem::path sdRoot_;
    adapters::platform::SdPathPolicy policy_;
};

} // namespace deluge::host
