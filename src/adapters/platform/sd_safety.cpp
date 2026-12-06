// SPDX-License-Identifier: GPL-3.0-or-later
#include "sd_safety.hpp"
#include <cctype>
#include <vector>

namespace deluge::adapters::platform {
namespace {

bool equalsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::toupper(ca) != std::toupper(cb)) return false;
    }
    return true;
}

bool isIllegalFat32Char(unsigned char c) noexcept {
    if (c < 0x20u || c == 0x7Fu) return true;
    switch (c) {
        case ':':
        case '*':
        case '?':
        case '"':
        case '<':
        case '>':
        case '|':
            return true;
        default:
            return false;
    }
}

} // namespace

std::expected<std::string, SdPolicyError> SdPathPolicy::normalizePath(std::string_view rawPath) {
    if (rawPath.empty()) return std::unexpected(SdPolicyError::EmptyPath);
    for (char ch : rawPath) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (isIllegalFat32Char(c)) return std::unexpected(SdPolicyError::InvalidCharacter);
    }

    std::vector<std::string_view> segments;
    std::size_t i = 0;
    while (i < rawPath.size()) {
        while (i < rawPath.size() && (rawPath[i] == '/' || rawPath[i] == '\\')) ++i;
        if (i >= rawPath.size()) break;
        const std::size_t start = i;
        while (i < rawPath.size() && rawPath[i] != '/' && rawPath[i] != '\\') ++i;
        const auto seg = rawPath.substr(start, i - start);
        if (seg == "." || seg == "..") {
            return std::unexpected(SdPolicyError::PathTraversal);
        }
        segments.push_back(seg);
    }

    if (segments.empty()) return std::unexpected(SdPolicyError::EmptyPath);

    std::string normalized;
    for (const auto seg : segments) {
        normalized.push_back('/');
        normalized.append(seg);
    }
    return normalized;
}

std::expected<SdPathPolicy, SdPolicyError> SdPathPolicy::create(std::string_view sandboxPrefix) {
    auto norm = normalizePath(sandboxPrefix);
    if (!norm) return std::unexpected(norm.error());
    // Sandbox prefix must never be a protected standard Deluge user directory.
    for (std::string_view prot : {"/SONGS", "/SYNTHS", "/KITS", "/SAMPLES", "/RECORDINGS"}) {
        if (equalsIgnoreCaseAscii(*norm, prot)) {
            return std::unexpected(SdPolicyError::ProtectedPath);
        }
    }
    return SdPathPolicy(std::move(*norm));
}

bool SdPathPolicy::isInsideSandbox(std::string_view normalizedPath) const noexcept {
    if (normalizedPath.size() <= sandboxPrefix_.size() + 1u) return false;
    if (!equalsIgnoreCaseAscii(normalizedPath.substr(0, sandboxPrefix_.size()), sandboxPrefix_)) {
        return false;
    }
    return normalizedPath[sandboxPrefix_.size()] == '/';
}

std::expected<std::string, SdPolicyError> SdPathPolicy::validateRead(std::string_view rawPath) const {
    return normalizePath(rawPath);
}

std::expected<std::string, SdPolicyError> SdPathPolicy::validateWrite(std::string_view rawPath) const {
    auto norm = normalizePath(rawPath);
    if (!norm) return std::unexpected(norm.error());
    if (!isInsideSandbox(*norm)) {
        return std::unexpected(SdPolicyError::WriteOutsideSandbox);
    }
    return norm;
}

std::expected<std::string, SdPolicyError> SdPathPolicy::validateDelete(std::string_view rawPath) const {
    auto norm = normalizePath(rawPath);
    if (!norm) return std::unexpected(norm.error());
    if (!isInsideSandbox(*norm)) {
        return std::unexpected(SdPolicyError::DeleteOutsideSandbox);
    }
    return norm;
}

std::expected<std::string, SdPolicyError> SdPathPolicy::redirectSavePath(std::string_view rawPath) const {
    auto norm = normalizePath(rawPath);
    if (!norm) return std::unexpected(norm.error());
    if (isInsideSandbox(*norm)) {
        return norm;
    }
    if (equalsIgnoreCaseAscii(*norm, sandboxPrefix_)) {
        return std::unexpected(SdPolicyError::WriteOutsideSandbox);
    }
    return sandboxPrefix_ + *norm;
}

} // namespace deluge::adapters::platform
