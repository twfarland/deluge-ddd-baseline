// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace deluge::adapters::platform {

enum class SdPolicyError {
    EmptyPath,
    InvalidCharacter,
    PathTraversal,
    WriteOutsideSandbox,
    DeleteOutsideSandbox,
    ProtectedPath
};

// Deterministic FAT32-aware SD sandbox policy preserving existing user SD card state.
// - Reads are permitted across user folders (/SONGS, /SYNTHS, /KITS, /SAMPLES, etc.)
//   and inside the sandbox prefix (/DELUGE_DDD/).
// - Writes and deletes are STRICTLY confined inside the sandbox prefix (/DELUGE_DDD/).
// - Copy-on-write helper `redirectSavePath` maps user paths into /DELUGE_DDD/... so
//   original user files are never overwritten.
class SdPathPolicy final {
public:
    static constexpr std::string_view kDefaultSandboxPrefix = "/DELUGE_DDD";

    static std::expected<SdPathPolicy, SdPolicyError> create(
        std::string_view sandboxPrefix = kDefaultSandboxPrefix);

    std::expected<std::string, SdPolicyError> validateRead(std::string_view rawPath) const;
    std::expected<std::string, SdPolicyError> validateWrite(std::string_view rawPath) const;
    std::expected<std::string, SdPolicyError> validateDelete(std::string_view rawPath) const;

    // Copy-on-write save redirect:
    //   "/SONGS/TRACK1.XML"            -> "/DELUGE_DDD/SONGS/TRACK1.XML"
    //   "/DELUGE_DDD/SONGS/TRACK1.XML" -> "/DELUGE_DDD/SONGS/TRACK1.XML"
    std::expected<std::string, SdPolicyError> redirectSavePath(std::string_view rawPath) const;

    bool isInsideSandbox(std::string_view normalizedPath) const noexcept;
    std::string_view sandboxPrefix() const noexcept { return sandboxPrefix_; }

private:
    explicit SdPathPolicy(std::string prefix) : sandboxPrefix_(std::move(prefix)) {}
    static std::expected<std::string, SdPolicyError> normalizePath(std::string_view rawPath);

    std::string sandboxPrefix_;
};

} // namespace deluge::adapters::platform
