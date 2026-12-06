// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <optional>
#include <utility>

namespace deluge::adapters::persistence {
namespace {

constexpr std::size_t kMaxInputBytes = 1024u * 1024u;
constexpr std::size_t kMaxXmlDepth = 32u;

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

class XmlParser final {
public:
    explicit XmlParser(std::string_view input) : in_(input) {}

    std::expected<XmlNode, ImportError> parseRoot() {
        if (auto ok = skipMisc(); !ok) return std::unexpected(ok.error());
        if (pos_ >= in_.size() || in_[pos_] != '<') {
            return std::unexpected(ImportError::MalformedXml);
        }
        auto root = parseElement(0);
        if (!root) return std::unexpected(root.error());
        if (auto ok = skipMisc(); !ok) return std::unexpected(ok.error());
        if (pos_ != in_.size()) return std::unexpected(ImportError::MalformedXml);
        return root;
    }

private:
    void skipWs() noexcept {
        while (pos_ < in_.size() && std::isspace(static_cast<unsigned char>(in_[pos_]))) ++pos_;
    }

    std::expected<void, ImportError> skipMisc() {
        for (;;) {
            skipWs();
            if (startsWith("<?")) {
                const auto end = in_.find("?>", pos_ + 2);
                if (end == std::string_view::npos) {
                    return std::unexpected(ImportError::MalformedXml);
                }
                pos_ = end + 2;
            } else if (startsWith("<!--")) {
                const auto end = in_.find("-->", pos_ + 4);
                if (end == std::string_view::npos) {
                    return std::unexpected(ImportError::MalformedXml);
                }
                pos_ = end + 3;
            } else {
                return {};
            }
        }
    }

    static bool appendUtf8(std::string& out, std::uint32_t cp) {
        if (cp == 0 || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
            return false;
        }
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

    static std::expected<std::string, ImportError> decodeAttrEntities(std::string_view raw) {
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
                const auto* first = digits.data();
                const auto* last = digits.data() + digits.size();
                auto [ptr, ec] = std::from_chars(first, last, cp, base);
                if (ec != std::errc{} || ptr != last || !appendUtf8(out, cp)) {
                    return std::unexpected(ImportError::MalformedXml);
                }
            } else {
                return std::unexpected(ImportError::MalformedXml);
            }
            i = semi;
        }
        return out;
    }

    bool startsWith(std::string_view prefix) const noexcept {
        return in_.substr(pos_).starts_with(prefix);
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

        XmlNode node{std::string(name), {}, {}};

        for (;;) {
            skipWs();
            if (pos_ >= in_.size()) return std::unexpected(ImportError::MalformedXml);
            if (startsWith("/>")) {
                pos_ += 2;
                return node;
            }
            if (in_[pos_] == '>') {
                ++pos_;
                break;
            }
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
            const auto val = in_.substr(valStart, pos_ - valStart);
            ++pos_;
            auto decoded = decodeAttrEntities(val);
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
                // Skip text content until next tag.
                while (pos_ < in_.size() && in_[pos_] != '<') ++pos_;
            }
        }
    }

    std::string_view in_;
    std::size_t pos_{0};
};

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

std::optional<std::uint32_t> parseHexU32(std::string_view sv) noexcept {
    if (sv.empty() || sv.size() > 8) return std::nullopt;
    std::uint32_t value = 0;
    for (char c : sv) {
        value <<= 4;
        if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(10 + (c - 'A'));
        else return std::nullopt;
    }
    return value;
}

// Official 4.x single-byte probability/iteration table (bytes 21..55 = 35 N-of-M presets).
std::optional<core::Condition> decodeOfficialConditionByte(
    std::uint8_t raw, std::vector<ImportDiagnostic>& diagnostics) {
    if (raw == 20) return core::Always{};
    if (raw >= 1 && raw <= 19) {
        auto pct = core::Percent::create(static_cast<unsigned>(raw) * 5u);
        if (!pct) return std::nullopt;
        return core::FreshPercent{*pct};
    }
    if ((raw & 0x80u) != 0) {
        const std::uint8_t base = static_cast<std::uint8_t>(raw & 0x7Fu);
        if (base >= 1 && base <= 19) {
            auto pct = core::Percent::create(static_cast<unsigned>(base) * 5u);
            if (!pct) return std::nullopt;
            return core::LatchedPercent{*pct};
        }
    }
    if (raw >= 21 && raw <= 55) {
        unsigned idx = static_cast<unsigned>(raw - 21);
        for (unsigned m = 2; m <= 8; ++m) {
            if (idx < m) {
                auto it = core::Iteration::create(idx + 1, m);
                if (!it) return std::nullopt;
                return *it;
            }
            idx -= m;
        }
    }
    diagnostics.push_back({
        DiagnosticSeverity::Warning,
        DiagnosticCode::UnsupportedConditionByte,
        "noteDataWithLift.probability",
        "Unsupported non-4.x condition byte (e.g. community Fill/Not-Fill); note skipped rather than silently altered"});
    return std::nullopt;
}

bool isKnownCommunityTag(std::string_view name) noexcept {
    return name == "sessionLayout" || name == "gridLayout" || name == "stutterRate" ||
           name == "chordKeyboard" || name == "noteDataWithSplitProb" ||
           name == "noteDataWithIteranceAndFill" || name == "dx7" || name == "communityFeatures";
}

void checkFirmwareVersion(std::string_view fw, std::vector<ImportDiagnostic>& diagnostics) {
    bool isCommunity = fw.starts_with("c") || fw.starts_with("C");
    if (!isCommunity) {
        std::string lower;
        lower.reserve(fw.size());
        for (char c : fw) {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        isCommunity = (lower.find("community") != std::string::npos);
    }
    if (isCommunity) {
        diagnostics.push_back({
            DiagnosticSeverity::Warning,
            DiagnosticCode::UnsupportedCommunityFirmware,
            "firmwareVersion",
            "Community firmware tag detected; official 4.x semantics enforced and community extensions diagnosed"});
    }
}

void scanCommunityAttributesAndChildren(const XmlNode& node, std::vector<ImportDiagnostic>& diagnostics) {
    for (const auto& [k, v] : node.attributes) {
        if (isKnownCommunityTag(k)) {
            const auto code = (k == "noteDataWithSplitProb" || k == "noteDataWithIteranceAndFill")
                                  ? DiagnosticCode::UnsupportedCommunityNoteFormat
                                  : DiagnosticCode::UnsupportedCommunityTag;
            diagnostics.push_back({
                DiagnosticSeverity::Warning,
                code,
                k,
                "Unsupported community attribute ignored to preserve official 4.x semantics"});
        }
    }
    for (const auto& child : node.children) {
        if (isKnownCommunityTag(child.name)) {
            diagnostics.push_back({
                DiagnosticSeverity::Warning,
                DiagnosticCode::UnsupportedCommunityTag,
                child.name,
                "Unsupported community element ignored to preserve official 4.x semantics"});
        }
    }
}

ImportedPatchSummary parseSoundPatchSummary(const XmlNode& soundNode) {
    ImportedPatchSummary patch;
    if (auto name = soundNode.attr("name")) patch.name = std::string(*name);
    if (auto mode = soundNode.attr("mode")) patch.mode = std::string(*mode);
    if (const auto* osc1 = soundNode.firstChild("osc1")) {
        if (auto type = osc1->attr("type")) patch.osc1Type = std::string(*type);
        if (auto fileName = osc1->attr("fileName")) patch.samplePath = std::string(*fileName);
        if (patch.samplePath.empty()) {
            if (const auto* ranges = osc1->firstChild("sampleRanges")) {
                if (const auto* r0 = ranges->firstChild("sampleRange")) {
                    if (auto fn = r0->attr("fileName")) patch.samplePath = std::string(*fn);
                }
            }
        }
    }
    if (const auto* osc2 = soundNode.firstChild("osc2")) {
        if (auto type = osc2->attr("type")) patch.osc2Type = std::string(*type);
    }
    if (const auto* params = soundNode.firstChild("defaultParams")) {
        if (auto a = params->attr("env1Attack")) patch.attack = parseInt<std::int32_t>(*a).value_or(0);
        if (auto d = params->attr("env1Decay")) patch.decay = parseInt<std::int32_t>(*d).value_or(0);
        if (auto s = params->attr("env1Sustain")) patch.sustain = parseInt<std::int32_t>(*s).value_or(0);
        if (auto r = params->attr("env1Release")) patch.release = parseInt<std::int32_t>(*r).value_or(0);
        if (auto f = params->attr("lpfFrequency")) patch.lpfFrequency = parseInt<std::int32_t>(*f).value_or(0);
        if (auto q = params->attr("lpfResonance")) patch.lpfResonance = parseInt<std::int32_t>(*q).value_or(0);
    }
    return patch;
}

std::expected<std::vector<core::Note>, ImportError> parseOfficialNoteDataWithLift(
    std::string_view hexStr,
    core::Pitch pitch,
    core::TickDuration loopLength,
    std::uint32_t& nextNoteId,
    std::vector<ImportDiagnostic>& diagnostics) {
    if (!hexStr.starts_with("0x") && !hexStr.starts_with("0X")) {
        return std::unexpected(ImportError::InvalidNoteHex);
    }
    hexStr.remove_prefix(2);
    if (hexStr.size() % 22 != 0) return std::unexpected(ImportError::InvalidNoteHex);

    std::vector<core::Note> notes;
    const std::size_t count = hexStr.size() / 22;
    notes.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        const auto rec = hexStr.substr(i * 22, 22);
        const auto pos = parseHexU32(rec.substr(0, 8));
        const auto len = parseHexU32(rec.substr(8, 8));
        const auto vel = parseHexU32(rec.substr(16, 2));
        const auto lift = parseHexU32(rec.substr(18, 2));
        const auto prob = parseHexU32(rec.substr(20, 2));
        if (!pos || !len || !vel || !lift || !prob) {
            return std::unexpected(ImportError::InvalidNoteHex);
        }
        auto cond = decodeOfficialConditionByte(static_cast<std::uint8_t>(*prob), diagnostics);
        if (!cond) {
            // Skip unsupported community condition note rather than silently mutating it to Always.
            continue;
        }
        auto nid = core::NoteId::create(nextNoteId++);
        auto tickPos = core::TickPosition::create(*pos);
        auto velocity = core::Velocity::create(*vel);
        if (!nid || !tickPos || !velocity) return std::unexpected(ImportError::DomainValidationFailed);

        core::Articulation art = core::SustainedLoop{};
        if (*pos == 0 && *len == loopLength.value()) {
            art = core::SustainedLoop{};
        } else {
            auto dur = core::TickDuration::create(*len);
            if (!dur) return std::unexpected(ImportError::DomainValidationFailed);
            art = core::FiniteGate{*dur};
        }

        auto note = core::Note::create(*nid, *tickPos, pitch, *velocity, art, *cond);
        if (!note) return std::unexpected(ImportError::DomainValidationFailed);
        notes.push_back(std::move(*note));
    }
    return notes;
}

struct TrackBuilder final {
    core::TrackId id;
    core::TrackKind kind;
    std::string name;
    ImportedPatchSummary patch;
    std::vector<core::ClipDefinition> clips;
};

struct SectionSpec final {
    core::SectionId id;
    std::uint16_t maxRepeats;
    std::vector<core::ClipId> clipIds;
};

std::expected<std::vector<TrackBuilder>, ImportError> parseInstrumentsSection(
    const XmlNode& root, std::vector<ImportDiagnostic>& diagnostics) {
    std::vector<TrackBuilder> builders;
    std::uint32_t nextTrackId = 1;
    const auto* instruments = root.firstChild("instruments");
    if (!instruments) return builders;

    for (const auto& inst : instruments->children) {
        scanCommunityAttributesAndChildren(inst, diagnostics);
        if (inst.name == "sound") {
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
            auto patch = parseSoundPatchSummary(inst);
            builders.push_back({*tid, core::TrackKind::Synth, patch.name, std::move(patch), {}});
        } else if (inst.name == "kit") {
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
            ImportedPatchSummary patch;
            if (auto name = inst.attr("name")) patch.name = std::string(*name);
            if (const auto* sources = inst.firstChild("soundSources")) {
                for (const auto& snd : sources->children) {
                    if (snd.name != "sound") continue;
                    auto sp = parseSoundPatchSummary(snd);
                    patch.drumSamplePaths.push_back(std::move(sp.samplePath));
                }
            }
            builders.push_back({*tid, core::TrackKind::Kit, patch.name, std::move(patch), {}});
        }
    }
    return builders;
}

std::expected<std::vector<SectionSpec>, ImportError> parseSectionsList(const XmlNode& root) {
    std::vector<SectionSpec> specs;
    const auto* sectionsNode = root.firstChild("sections");
    if (!sectionsNode) return specs;

    for (const auto& sec : sectionsNode->children) {
        if (sec.name != "section") continue;
        auto idInt = parseInt<int>(sec.attr("id").value_or(""));
        auto repInt = parseInt<int>(sec.attr("numRepeats").value_or("-1"));
        if (!idInt || !repInt || *repInt > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(ImportError::InvalidAttributeValue);
        }
        auto sid = core::SectionId::create(*idInt);
        if (!sid) return std::unexpected(ImportError::DomainValidationFailed);
        const std::uint16_t maxRep = (*repInt <= 0) ? 0u : static_cast<std::uint16_t>(*repInt);
        specs.push_back({*sid, maxRep, {}});
    }
    return specs;
}

std::expected<core::SynthClip, ImportError> parseSynthClipNode(
    const XmlNode& clipNode,
    core::ClipId cid,
    core::TickDuration loopLen,
    std::uint32_t& nextNoteId,
    std::vector<ImportDiagnostic>& diagnostics) {
    std::vector<core::Note> clipNotes;
    if (const auto* rowsNode = clipNode.firstChild("noteRows")) {
        for (const auto& rowNode : rowsNode->children) {
            if (rowNode.name != "noteRow") continue;
            scanCommunityAttributesAndChildren(rowNode, diagnostics);
            const auto yInt = parseInt<std::int32_t>(rowNode.attr("y").value_or(""));
            if (!yInt) return std::unexpected(ImportError::InvalidAttributeValue);
            auto pitch = core::Pitch::create(*yInt);
            if (!pitch) return std::unexpected(ImportError::DomainValidationFailed);
            if (auto hex = rowNode.attr("noteDataWithLift")) {
                auto parsed = parseOfficialNoteDataWithLift(*hex, *pitch, loopLen, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                for (auto& n : *parsed) clipNotes.push_back(std::move(n));
            }
        }
    }
    auto clip = core::Clip::create(cid, loopLen, clipNotes);
    if (!clip) return std::unexpected(ImportError::DomainValidationFailed);
    return core::SynthClip{std::move(*clip)};
}

std::expected<core::KitClip, ImportError> parseKitClipNode(
    const XmlNode& clipNode,
    core::ClipId cid,
    core::TickDuration loopLen,
    std::uint32_t& nextNoteId,
    std::vector<ImportDiagnostic>& diagnostics) {
    std::vector<core::KitRow> kitRows;
    std::uint32_t nextRowId = 1;
    if (const auto* rowsNode = clipNode.firstChild("noteRows")) {
        for (const auto& rowNode : rowsNode->children) {
            if (rowNode.name != "noteRow") continue;
            scanCommunityAttributesAndChildren(rowNode, diagnostics);
            const auto rowLenVal = rowNode.attr("length")
                                       ? parseInt<std::uint32_t>(*rowNode.attr("length"))
                                       : std::optional<std::uint32_t>(loopLen.value());
            if (!rowLenVal) return std::unexpected(ImportError::InvalidAttributeValue);
            auto rowLoop = core::TickDuration::create(*rowLenVal);
            auto rid = core::DrumRowId::create(nextRowId++);
            if (!rowLoop || !rid) return std::unexpected(ImportError::DomainValidationFailed);

            std::int32_t yVal = static_cast<std::int32_t>(35u + rid->value());
            if (auto yAttr = rowNode.attr("y")) {
                auto parsedY = parseInt<std::int32_t>(*yAttr);
                if (!parsedY) return std::unexpected(ImportError::InvalidAttributeValue);
                yVal = *parsedY;
            }
            auto pitch = core::Pitch::create(yVal);
            if (!pitch) return std::unexpected(ImportError::DomainValidationFailed);

            std::vector<core::Note> rowNotes;
            if (auto hex = rowNode.attr("noteDataWithLift")) {
                auto parsed = parseOfficialNoteDataWithLift(*hex, *pitch, *rowLoop, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                rowNotes = std::move(*parsed);
            }
            auto kitRow = core::KitRow::create(*rid, *pitch, *rowLoop, rowNotes);
            if (!kitRow) return std::unexpected(ImportError::DomainValidationFailed);
            kitRows.push_back(std::move(*kitRow));
        }
    }
    auto kitClip = core::KitClip::create(cid, loopLen, kitRows);
    if (!kitClip) return std::unexpected(ImportError::DomainValidationFailed);
    return std::move(*kitClip);
}

std::expected<void, ImportError> parseSessionClips(
    const XmlNode& root,
    std::vector<TrackBuilder>& trackBuilders,
    std::vector<SectionSpec>& sectionSpecs,
    std::vector<ImportDiagnostic>& diagnostics) {
    auto findOrAddSection = [&](core::SectionId sid) -> SectionSpec& {
        for (auto& s : sectionSpecs) {
            if (s.id == sid) return s;
        }
        sectionSpecs.push_back({sid, 0u, {}});
        return sectionSpecs.back();
    };

    std::uint32_t nextClipId = 1;
    std::uint32_t nextNoteId = 1;
    const auto* clipsNode = root.firstChild("sessionClips");
    if (!clipsNode) return {};

    for (const auto& clipNode : clipsNode->children) {
        if (clipNode.name != "instrumentClip") continue;
        scanCommunityAttributesAndChildren(clipNode, diagnostics);

        const auto lenInt = parseInt<std::uint32_t>(clipNode.attr("length").value_or(""));
        const auto secInt = parseInt<int>(clipNode.attr("section").value_or("0"));
        if (!lenInt || !secInt) return std::unexpected(ImportError::InvalidAttributeValue);
        auto loopLen = core::TickDuration::create(*lenInt);
        auto sid = core::SectionId::create(*secInt);
        auto cid = core::ClipId::create(nextClipId++);
        if (!loopLen || !sid || !cid) return std::unexpected(ImportError::DomainValidationFailed);

        const auto presetName = clipNode.attr("instrumentPresetName").value_or("");
        auto it = std::find_if(trackBuilders.begin(), trackBuilders.end(),
                               [&](const TrackBuilder& tb) { return tb.name == presetName; });
        if (it == trackBuilders.end()) return std::unexpected(ImportError::DomainValidationFailed);

        if (clipNode.firstChild("params") || clipNode.firstChild("modKnobs")) {
            it->patch.hasClipOverride = true;
            diagnostics.push_back({
                DiagnosticSeverity::Info,
                DiagnosticCode::ClipPatchOverridePresent,
                "instrumentClip.params",
                "Clip-level parameter override detected; preserved as clip-level override without mutating Track base patch"});
        }

        if (it->kind == core::TrackKind::Synth) {
            auto sc = parseSynthClipNode(clipNode, *cid, *loopLen, nextNoteId, diagnostics);
            if (!sc) return std::unexpected(sc.error());
            it->clips.push_back(std::move(*sc));
        } else {
            auto kc = parseKitClipNode(clipNode, *cid, *loopLen, nextNoteId, diagnostics);
            if (!kc) return std::unexpected(kc.error());
            it->clips.push_back(std::move(*kc));
        }
        findOrAddSection(*sid).clipIds.push_back(*cid);
    }
    return {};
}

std::expected<std::optional<core::Arrangement>, ImportError> parseArrangementSection(
    const XmlNode& root, const core::Project& project) {
    const auto* arrNode = root.firstChild("arrangement");
    if (!arrNode) return std::optional<core::Arrangement>{};

    std::vector<core::ArrangementRegion> regions;
    std::uint32_t autoRegionId = 1;
    for (const auto& regNode : arrNode->children) {
        if (regNode.name != "region") continue;
        const auto rawId = regNode.attr("id")
                               ? parseInt<std::uint32_t>(*regNode.attr("id"))
                               : std::optional<std::uint32_t>(autoRegionId++);
        const auto rawTrack = parseInt<std::uint32_t>(regNode.attr("trackId").value_or(""));
        const auto rawClip = parseInt<std::uint32_t>(regNode.attr("clipId").value_or(""));
        const auto rawStart = parseInt<std::uint64_t>(regNode.attr("start").value_or(""));
        const auto rawLen = parseInt<std::uint32_t>(regNode.attr("length").value_or(""));
        if (!rawId || !rawTrack || !rawClip || !rawStart || !rawLen) {
            return std::unexpected(ImportError::InvalidAttributeValue);
        }
        auto rid = core::RegionId::create(*rawId);
        auto tid = core::TrackId::create(*rawTrack);
        auto cid = core::ClipId::create(*rawClip);
        auto start = core::AbsoluteTick::create(*rawStart);
        auto len = core::TickDuration::create(*rawLen);
        if (!rid || !tid || !cid || !start || !len) return std::unexpected(ImportError::DomainValidationFailed);

        bool refValid = false;
        for (const auto& tr : project.tracks()) {
            if (tr.id() == *tid) {
                for (const auto& cd : tr.clips()) {
                    if (core::clipIdOf(cd) == *cid) { refValid = true; break; }
                }
                break;
            }
        }
        if (!refValid) return std::unexpected(ImportError::DomainValidationFailed);
        regions.push_back(core::ArrangementRegion{*rid, *tid, *cid, *start, *len});
    }
    auto builtArr = core::Arrangement::create(regions);
    if (!builtArr) return std::unexpected(ImportError::DomainValidationFailed);
    return std::optional<core::Arrangement>{std::move(*builtArr)};
}

std::uint16_t parseSongBpm(const XmlNode& root) noexcept {
    if (auto tpttAttr = root.attr("timePerTimerTick")) {
        if (auto tptt = parseInt<std::uint64_t>(*tpttAttr); tptt && *tptt > 0u) {
            const std::uint64_t computed = (44100ULL * 60ULL + (*tptt * 12ULL)) / (*tptt * 24ULL);
            return static_cast<std::uint16_t>(std::clamp<std::uint64_t>(computed, 20ULL, 300ULL));
        }
    }
    return 120u;
}

} // namespace

std::expected<ImportedSong, ImportError> importOfficialSongXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxInputBytes) return std::unexpected(ImportError::InputTooLarge);
    XmlParser parser(xmlBytes);
    auto root = parser.parseRoot();
    if (!root) return std::unexpected(root.error());
    if (root->name != "song") return std::unexpected(ImportError::UnexpectedRootElement);

    std::vector<ImportDiagnostic> diagnostics;
    std::string firmwareVersion;
    if (auto fw = root->attr("firmwareVersion")) {
        firmwareVersion = std::string(*fw);
        checkFirmwareVersion(firmwareVersion, diagnostics);
    }
    scanCommunityAttributesAndChildren(*root, diagnostics);

    auto trackBuilders = parseInstrumentsSection(*root, diagnostics);
    if (!trackBuilders) return std::unexpected(trackBuilders.error());
    auto sectionSpecs = parseSectionsList(*root);
    if (!sectionSpecs) return std::unexpected(sectionSpecs.error());
    if (auto ok = parseSessionClips(*root, *trackBuilders, *sectionSpecs, diagnostics); !ok) {
        return std::unexpected(ok.error());
    }

    std::vector<core::Track> tracks;
    std::vector<ImportedPatchSummary> trackPatches;
    tracks.reserve(trackBuilders->size());
    trackPatches.reserve(trackBuilders->size());
    for (auto& tb : *trackBuilders) {
        auto tr = core::Track::create(tb.id, tb.kind, tb.clips);
        if (!tr) return std::unexpected(ImportError::DomainValidationFailed);
        tracks.push_back(std::move(*tr));
        trackPatches.push_back(std::move(tb.patch));
    }

    std::vector<core::Section> sections;
    sections.reserve(sectionSpecs->size());
    for (const auto& ss : *sectionSpecs) {
        auto sec = core::Section::create(ss.id, ss.maxRepeats, ss.clipIds);
        if (!sec) return std::unexpected(ImportError::DomainValidationFailed);
        sections.push_back(std::move(*sec));
    }

    auto project = core::Project::create(tracks, sections);
    if (!project) return std::unexpected(ImportError::DomainValidationFailed);

    if (root->firstChild("arrangementOnlyTracks")) {
        diagnostics.push_back({
            DiagnosticSeverity::Warning,
            DiagnosticCode::UnsupportedArrangementOnlyTrack,
            "arrangementOnlyTracks",
            "Legacy arrangementOnlyTracks element detected; explicit <arrangement> regions are supported"});
    }

    auto arrangement = parseArrangementSection(*root, *project);
    if (!arrangement) return std::unexpected(arrangement.error());

    return ImportedSong{
        std::move(firmwareVersion),
        std::move(*project),
        std::move(trackPatches),
        std::move(diagnostics),
        std::move(*arrangement),
        parseSongBpm(*root)};
}

std::expected<ImportedSynthPreset, ImportError> importOfficialSynthPresetXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxInputBytes) return std::unexpected(ImportError::InputTooLarge);
    XmlParser parser(xmlBytes);
    auto root = parser.parseRoot();
    if (!root) return std::unexpected(root.error());
    if (root->name != "sound") return std::unexpected(ImportError::UnexpectedRootElement);

    std::vector<ImportDiagnostic> diagnostics;
    std::string firmwareVersion;
    if (auto fw = root->attr("firmwareVersion")) {
        firmwareVersion = std::string(*fw);
        checkFirmwareVersion(firmwareVersion, diagnostics);
    }
    scanCommunityAttributesAndChildren(*root, diagnostics);
    if (root->firstChild("noteRows") || root->firstChild("sessionClips")) {
        diagnostics.push_back({
            DiagnosticSeverity::Warning,
            DiagnosticCode::IgnoredPresetNoteData,
            "noteRows",
            "Synth presets exclude note patterns (CORE-002); embedded note data ignored"});
    }

    return ImportedSynthPreset{
        std::move(firmwareVersion),
        parseSoundPatchSummary(*root),
        std::move(diagnostics)};
}

std::expected<ImportedKitPreset, ImportError> importOfficialKitPresetXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxInputBytes) return std::unexpected(ImportError::InputTooLarge);
    XmlParser parser(xmlBytes);
    auto root = parser.parseRoot();
    if (!root) return std::unexpected(root.error());
    if (root->name != "kit") return std::unexpected(ImportError::UnexpectedRootElement);

    std::vector<ImportDiagnostic> diagnostics;
    std::string firmwareVersion;
    if (auto fw = root->attr("firmwareVersion")) {
        firmwareVersion = std::string(*fw);
        checkFirmwareVersion(firmwareVersion, diagnostics);
    }
    scanCommunityAttributesAndChildren(*root, diagnostics);
    if (root->firstChild("noteRows") || root->firstChild("sessionClips")) {
        diagnostics.push_back({
            DiagnosticSeverity::Warning,
            DiagnosticCode::IgnoredPresetNoteData,
            "noteRows",
            "Kit presets exclude note patterns (CORE-002); embedded note data ignored"});
    }

    std::vector<ImportedPatchSummary> drums;
    if (const auto* sources = root->firstChild("soundSources")) {
        for (const auto& child : sources->children) {
            if (child.name == "sound") {
                scanCommunityAttributesAndChildren(child, diagnostics);
                drums.push_back(parseSoundPatchSummary(child));
            }
        }
    }

    return ImportedKitPreset{
        std::move(firmwareVersion),
        std::move(drums),
        std::move(diagnostics)};
}

} // namespace deluge::adapters::persistence
