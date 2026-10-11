// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "composition.hpp"
#include <cstddef>
#include <optional>

namespace deluge::core {
struct CodecLimits { std::size_t bytes, notes; };
enum class CodecErrorCode { NoteLimit, LengthOverflow, ByteLimit, Truncated, BadMagic,
    UnsupportedVersion, TrailingBytes, InvalidRecord, InvalidComposition };
struct CodecError {
    CodecErrorCode code;
    std::optional<ValidationError> cause = std::nullopt;
    bool operator==(const CodecError&) const = default;
};
// Native authored-only v1; explicit finite limits, not a total CPU/memory budget.
std::expected<std::vector<std::byte>, CodecError> encodeClip(const Clip&, CodecLimits);
std::expected<Clip, CodecError> decodeClip(std::span<const std::byte>, CodecLimits);
} // namespace deluge::core
