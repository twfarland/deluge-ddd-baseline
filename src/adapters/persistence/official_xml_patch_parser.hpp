// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mini_xml_parser.hpp"
#include "official_xml_importer.hpp"
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace deluge::adapters::persistence::detail {

template <typename Int>
std::optional<Int> parseInt(std::string_view sv) noexcept {
    if (sv.empty()) return std::nullopt;
    Int value{};
    const auto* first = sv.data();
    const auto* last = sv.data() + sv.size();
    auto [ptr, ec] = std::from_chars(first, last, value, 10);
    if (ec != std::errc{} || ptr != last) return std::nullopt;
    return value;
}

std::optional<std::uint32_t> parseHexU32(std::string_view sv) noexcept;
std::optional<std::int32_t> parseOfficialParamInt32(std::string_view sv) noexcept;
std::optional<core::Condition> decodeOfficialConditionByte(
    std::uint8_t raw, std::vector<ImportDiagnostic>& diagnostics);
void checkFirmwareVersion(std::string_view fw, std::vector<ImportDiagnostic>& diagnostics);
void scanCommunityAttributesAndChildren(const XmlNode& node, std::vector<ImportDiagnostic>& diagnostics);
ImportedPatchSummary parseSoundPatchSummary(const XmlNode& soundNode);
ImportedPatchSummary parseKitPatchSummary(const XmlNode& kitNode);
void parseDefaultParamsNode(const XmlNode& params, ImportedPatchSummary& patch);
void parseDrumSoundParamsNode(const XmlNode& params, ImportedDrumPatch& drum);
void parseClipExtensions(
    const XmlNode& clipNode,
    ImportedPatchSummary& patch,
    std::vector<ImportDiagnostic>& diagnostics);
std::vector<core::Note> parseXmlNotesList(
    const XmlNode& notesNode,
    core::Pitch pitch,
    core::TickDuration loopLength,
    std::uint32_t& nextNoteId);
std::uint16_t scaleMaskForName(std::string_view name) noexcept;

} // namespace deluge::adapters::persistence::detail
