// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "codec.hpp"
#include "project.hpp"
#include <cstddef>
#include <expected>
#include <span>
#include <vector>

namespace deluge::core {

struct ProjectCodecLimits final {
    std::size_t bytes;
    std::size_t tracks;
    std::size_t clips;
    std::size_t rows;
    std::size_t notes;
    std::size_t sections;
};

enum class ProjectCodecError {
    ByteLimit,
    TrackLimit,
    ClipLimit,
    RowLimit,
    NoteLimit,
    SectionLimit,
    Truncated,
    BadMagic,
    UnsupportedVersion,
    InvalidTag,
    TrailingBytes,
    InvalidClipPayload,
    InvalidProject
};

// Pure bounded canonical little-endian native Project v1 codec ("DPRJ").
// Embeds canonical DCLP v1 payloads for SynthClips and KitRow note sequences.
// Finite limits are enforced before allocations; errors expose no partial values.
std::expected<std::vector<std::byte>, ProjectCodecError> encodeProject(
    const Project& project, ProjectCodecLimits limits);

std::expected<Project, ProjectCodecError> decodeProject(
    std::span<const std::byte> bytes, ProjectCodecLimits limits);

} // namespace deluge::core
