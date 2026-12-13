// SPDX-License-Identifier: GPL-3.0-or-later
#include "mini_xml_parser.hpp"
#include <cctype>
#include <charconv>
#include <cstdint>

namespace deluge::adapters::persistence::detail {
namespace {

constexpr std::size_t kMaxXmlDepth = 32u;

bool appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp == 0 || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
    return true;
}

std::expected<std::string, ImportError> decodeAttrEntities(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '&') {
            out.push_back(raw[i]);
            continue;
        }
        const auto semi = raw.find(';', i + 1);
        if (semi == std::string_view::npos) return std::unexpected(ImportError::MalformedXml);
        const auto ent = raw.substr(i + 1, semi - (i + 1));
        if (ent == "amp") out.push_back('&');
        else if (ent == "lt") out.push_back('<');
        else if (ent == "gt") out.push_back('>');
        else if (ent == "quot") out.push_back('"');
        else if (ent == "apos") out.push_back('\'');
        else if (ent.size() >= 2 && ent[0] == '#') {
            std::uint32_t cp = 0;
            const bool isHex = (ent[1] == 'x' || ent[1] == 'X');
            const auto digits = isHex ? ent.substr(2) : ent.substr(1);
            if (digits.empty()) return std::unexpected(ImportError::MalformedXml);
            const int base = isHex ? 16 : 10;
            auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), cp, base);
            if (ec != std::errc{} || ptr != digits.data() + digits.size() || !appendUtf8(out, cp)) {
                return std::unexpected(ImportError::MalformedXml);
            }
        } else {
            return std::unexpected(ImportError::MalformedXml);
        }
        i = semi;
    }
    return out;
}

class MiniXmlParser final {
public:
    explicit MiniXmlParser(std::string_view input) : in_(input) {}

    std::expected<XmlNode, ImportError> parseRoot() {
        if (in_.size() >= 3u &&
            static_cast<unsigned char>(in_[0]) == 0xEFu &&
            static_cast<unsigned char>(in_[1]) == 0xBBu &&
            static_cast<unsigned char>(in_[2]) == 0xBFu) {
            pos_ = 3u;
        }
        std::string preambleFw;
        for (int pre = 0; pre < 4; ++pre) {
            if (auto ok = skipMisc(); !ok) return std::unexpected(ok.error());
            if (pos_ >= in_.size() || in_[pos_] != '<') return std::unexpected(ImportError::MalformedXml);
            auto elem = parseElement(0);
            if (!elem) return std::unexpected(elem.error());
            if (elem->name == "firmwareVersion" || elem->name == "earliestCompatibleFirmware") {
                if (elem->name == "firmwareVersion" && !elem->text.empty()) preambleFw = elem->text;
                continue;
            }
            if (!preambleFw.empty() && !elem->attr("firmwareVersion")) {
                elem->attributes.emplace_back("firmwareVersion", std::move(preambleFw));
            }
            if (auto ok = skipMisc(); !ok) return std::unexpected(ok.error());
            if (pos_ != in_.size()) return std::unexpected(ImportError::MalformedXml);
            return elem;
        }
        return std::unexpected(ImportError::MalformedXml);
    }

private:
    void skipWs() noexcept {
        while (pos_ < in_.size() && std::isspace(static_cast<unsigned char>(in_[pos_]))) ++pos_;
    }

    bool startsWith(std::string_view prefix) const noexcept {
        return in_.substr(pos_).starts_with(prefix);
    }

    std::expected<void, ImportError> skipMisc() {
        for (;;) {
            skipWs();
            if (startsWith("<?")) {
                const auto end = in_.find("?>", pos_ + 2);
                if (end == std::string_view::npos) return std::unexpected(ImportError::MalformedXml);
                pos_ = end + 2;
            } else if (startsWith("<!--")) {
                const auto end = in_.find("-->", pos_ + 4);
                if (end == std::string_view::npos) return std::unexpected(ImportError::MalformedXml);
                pos_ = end + 3;
            } else {
                return {};
            }
        }
    }

    std::string_view readName() noexcept {
        const std::size_t start = pos_;
        while (pos_ < in_.size()) {
            const unsigned char c = static_cast<unsigned char>(in_[pos_]);
            if (std::isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.') ++pos_;
            else break;
        }
        return in_.substr(start, pos_ - start);
    }

    std::expected<XmlNode, ImportError> parseElement(std::size_t depth) {
        if (depth >= kMaxXmlDepth) return std::unexpected(ImportError::MalformedXml);
        if (pos_ >= in_.size() || in_[pos_] != '<') return std::unexpected(ImportError::MalformedXml);
        ++pos_;
        const auto name = readName();
        if (name.empty()) return std::unexpected(ImportError::MalformedXml);

        XmlNode node{std::string(name), {}, {}, {}};
        for (;;) {
            skipWs();
            if (pos_ >= in_.size()) return std::unexpected(ImportError::MalformedXml);
            if (startsWith("/>")) { pos_ += 2; return node; }
            if (in_[pos_] == '>') { ++pos_; break; }
            const auto attrName = readName();
            if (attrName.empty()) return std::unexpected(ImportError::MalformedXml);
            skipWs();
            if (pos_ >= in_.size() || in_[pos_] != '=') return std::unexpected(ImportError::MalformedXml);
            ++pos_;
            skipWs();
            if (pos_ >= in_.size() || (in_[pos_] != '"' && in_[pos_] != '\'')) {
                return std::unexpected(ImportError::MalformedXml);
            }
            const char quote = in_[pos_++];
            const std::size_t valStart = pos_;
            while (pos_ < in_.size() && in_[pos_] != quote) ++pos_;
            if (pos_ >= in_.size()) return std::unexpected(ImportError::MalformedXml);
            auto decoded = decodeAttrEntities(in_.substr(valStart, pos_ - valStart));
            ++pos_;
            if (!decoded) return std::unexpected(decoded.error());
            node.attributes.emplace_back(std::string(attrName), std::move(*decoded));
        }

        for (;;) {
            if (auto ok = skipMisc(); !ok) return std::unexpected(ok.error());
            if (pos_ >= in_.size()) return std::unexpected(ImportError::MalformedXml);
            if (startsWith("</")) {
                pos_ += 2;
                const auto closeName = readName();
                skipWs();
                if (closeName != node.name || pos_ >= in_.size() || in_[pos_] != '>') {
                    return std::unexpected(ImportError::MalformedXml);
                }
                ++pos_;
                return node;
            }
            if (in_[pos_] == '<') {
                auto child = parseElement(depth + 1);
                if (!child) return std::unexpected(child.error());
                node.children.push_back(std::move(*child));
            } else {
                const std::size_t txtStart = pos_;
                while (pos_ < in_.size() && in_[pos_] != '<') ++pos_;
                std::string_view rawTxt = in_.substr(txtStart, pos_ - txtStart);
                while (!rawTxt.empty() && std::isspace(static_cast<unsigned char>(rawTxt.front()))) rawTxt.remove_prefix(1);
                while (!rawTxt.empty() && std::isspace(static_cast<unsigned char>(rawTxt.back()))) rawTxt.remove_suffix(1);
                if (!rawTxt.empty()) {
                    if (auto decoded = decodeAttrEntities(rawTxt)) node.text.append(*decoded);
                    else node.text.append(rawTxt);
                }
            }
        }
    }

    std::string_view in_;
    std::size_t pos_{0};
};

} // namespace

std::expected<XmlNode, ImportError> parseXmlDocument(std::string_view input) {
    MiniXmlParser parser(input);
    return parser.parseRoot();
}

} // namespace deluge::adapters::persistence::detail
