// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mini_xml_parser.hpp"
#include "official_xml_importer.hpp"
#include <cstdint>
#include <expected>
#include <optional>

namespace deluge::adapters::persistence::detail {

std::expected<std::optional<core::Arrangement>, ImportError> parseArrangementSection(
    const XmlNode& root, const core::Project& project);

ImportedSongMeta parseSongMeta(const XmlNode& root) noexcept;

std::uint16_t parseSongBpm(const XmlNode& root) noexcept;

} // namespace deluge::adapters::persistence::detail
