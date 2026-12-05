// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "official_xml_importer.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace deluge::adapters::persistence {

enum class ExportError {
    ByteLimit,
    PatchCountMismatch,
    InvalidPatchName,
    DuplicatePatchName,
    InvalidArrangement
};

// Encodes an official 4.x Condition alternative into its canonical single-byte wire code:
// Always=20, FreshPercent=p/5 (1..19), LatchedPercent=0x80|(p/5), Iteration(N,M)=21..55.
std::uint8_t encodeOfficialConditionByte(core::Condition condition) noexcept;

// Pure string/byte-span official 4.x XML song exporter (no filesystem I/O or globals).
// Round-trips Project (SynthClips, KitClips/KitRows, all official conditions, SustainedLoop,
// Sections) and optional Arrangement through `importOfficialSongXml`.
std::expected<std::string, ExportError> exportOfficialSongXml(
    const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches,
    const std::optional<core::Arrangement>& arrangement = std::nullopt,
    std::string_view firmwareVersion = "4.1.4",
    std::size_t maxOutputBytes = 1024u * 1024u);

// CORE-002: Synth and Kit preset exporters strictly exclude note patterns and clips.
std::expected<std::string, ExportError> exportOfficialSynthPresetXml(
    const ImportedPatchSummary& patch,
    std::string_view firmwareVersion = "4.1.4",
    std::size_t maxOutputBytes = 64u * 1024u);

std::expected<std::string, ExportError> exportOfficialKitPresetXml(
    std::span<const ImportedPatchSummary> drumPatches,
    std::string_view firmwareVersion = "4.1.4",
    std::size_t maxOutputBytes = 256u * 1024u);

} // namespace deluge::adapters::persistence
