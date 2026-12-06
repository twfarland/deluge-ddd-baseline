// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "official_xml_importer.hpp"
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace deluge::adapters::persistence::detail {

struct XmlNode final {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlNode> children;

    std::optional<std::string_view> attr(std::string_view key) const noexcept {
        for (const auto& kv : attributes) {
            if (kv.first == key) return kv.second;
        }
        return std::nullopt;
    }

    const XmlNode* firstChild(std::string_view tag) const noexcept {
        for (const auto& c : children) {
            if (c.name == tag) return &c;
        }
        return nullptr;
    }
};

std::expected<XmlNode, ImportError> parseXmlDocument(std::string_view input);

} // namespace deluge::adapters::persistence::detail
