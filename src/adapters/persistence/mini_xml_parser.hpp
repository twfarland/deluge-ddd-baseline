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
    std::string text;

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

    // Reads either an attribute (Official 3.x/4.x) or a child element's text (Official 1.x/2.x).
    std::optional<std::string_view> prop(std::string_view key) const noexcept {
        if (auto a = attr(key)) return a;
        if (const auto* ch = firstChild(key); ch && !ch->text.empty()) return ch->text;
        return std::nullopt;
    }
};

std::expected<XmlNode, ImportError> parseXmlDocument(std::string_view input);

} // namespace deluge::adapters::persistence::detail
