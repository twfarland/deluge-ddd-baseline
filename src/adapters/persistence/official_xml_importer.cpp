// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include "mini_xml_parser.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <optional>
#include <utility>

namespace deluge::adapters::persistence {
namespace {

using detail::XmlNode;
constexpr std::size_t kMaxInputBytes = 1024u * 1024u;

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

// Official 4.x XML encodes <defaultParams> values as signed 32-bit hex (e.g. "0x80000000")
// or signed decimal integers.
std::optional<std::int32_t> parseOfficialParamInt32(std::string_view sv) noexcept {
    if (sv.starts_with("0x") || sv.starts_with("0X")) {
        auto u = parseHexU32(sv.substr(2));
        if (!u) return std::nullopt;
        return static_cast<std::int32_t>(*u);
    }
    return parseInt<std::int32_t>(sv);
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

void parseDefaultParamsNode(const XmlNode& params, ImportedPatchSummary& patch) {
    if (auto a = params.attr("env1Attack")) patch.attack = parseOfficialParamInt32(*a).value_or(0);
    if (auto d = params.attr("env1Decay")) patch.decay = parseOfficialParamInt32(*d).value_or(0);
    if (auto s = params.attr("env1Sustain")) patch.sustain = parseOfficialParamInt32(*s).value_or(0);
    if (auto r = params.attr("env1Release")) patch.release = parseOfficialParamInt32(*r).value_or(0);
    if (auto f = params.attr("lpfFrequency")) patch.lpfFrequency = parseOfficialParamInt32(*f);
    if (auto q = params.attr("lpfResonance")) patch.lpfResonance = parseOfficialParamInt32(*q);
    if (auto f = params.attr("hpfFrequency")) patch.hpfFrequency = parseOfficialParamInt32(*f);
    if (auto q = params.attr("hpfResonance")) patch.hpfResonance = parseOfficialParamInt32(*q);
    if (auto v = params.attr("volume")) patch.volume = parseOfficialParamInt32(*v);
    if (auto p = params.attr("pan")) patch.pan = parseOfficialParamInt32(*p);
    if (auto rv = params.attr("reverbAmount")) patch.reverbAmount = parseOfficialParamInt32(*rv);
    if (auto dl = params.attr("delayFeedback")) patch.delayFeedback = parseOfficialParamInt32(*dl);
    if (auto dr = params.attr("delayRate")) patch.delayRate = parseOfficialParamInt32(*dr);
    if (auto v = params.attr("env2Attack")) patch.env2Attack = parseOfficialParamInt32(*v);
    if (auto v = params.attr("env2Decay")) patch.env2Decay = parseOfficialParamInt32(*v);
    if (auto v = params.attr("env2Sustain")) patch.env2Sustain = parseOfficialParamInt32(*v);
    if (auto v = params.attr("env2Release")) patch.env2Release = parseOfficialParamInt32(*v);
    if (auto v = params.attr("lfo1Rate")) patch.lfo1Rate = parseOfficialParamInt32(*v);
    if (auto v = params.attr("lfo2Rate")) patch.lfo2Rate = parseOfficialParamInt32(*v);
    if (auto v = params.attr("oscAVolume")) patch.oscAVolume = parseOfficialParamInt32(*v);
    if (auto v = params.attr("oscBVolume")) patch.oscBVolume = parseOfficialParamInt32(*v);
    if (auto v = params.attr("noiseVolume")) patch.noiseVolume = parseOfficialParamInt32(*v);
    if (auto v = params.attr("portamento")) patch.portamento = parseOfficialParamInt32(*v);
    if (auto v = params.attr("modFXRate")) patch.modFxRate = parseOfficialParamInt32(*v);
    if (auto v = params.attr("modFXDepth")) patch.modFxDepth = parseOfficialParamInt32(*v);
    if (auto v = params.attr("bitcrushAmount")) patch.bitcrushAmount = parseOfficialParamInt32(*v);
    if (auto v = params.attr("sampleRateReduction")) patch.sampleRateReduction = parseOfficialParamInt32(*v);
    if (auto v = params.attr("bass")) patch.bass = parseOfficialParamInt32(*v);
    if (auto v = params.attr("treble")) patch.treble = parseOfficialParamInt32(*v);
    if (auto v = params.attr("compressorShape")) patch.compressorShape = parseOfficialParamInt32(*v);
    if (auto v = params.attr("sidechainSend")) patch.sidechainSend = parseOfficialParamInt32(*v);
    if (auto v = params.attr("arpeggiatorGate")) patch.arpeggiator.gate = parseOfficialParamInt32(*v);
    if (auto v = params.attr("arpeggiatorRate")) patch.arpeggiator.rate = parseOfficialParamInt32(*v);
}

void parseSampleRangesNode(const XmlNode& ranges, ImportedPatchSummary& patch) {
    for (const auto& r : ranges.children) {
        if (r.name != "sampleRange") continue;
        ImportedSampleZone z{};
        if (auto fn = r.attr("fileName")) z.fileName = std::string(*fn);
        if (auto top = r.attr("rangeTopNote")) z.rangeTopNote = parseInt<std::int32_t>(*top).value_or(127);
        if (auto tr = r.attr("transpose")) z.transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (const auto* zone = r.firstChild("zone")) {
            if (auto s = zone->attr("startSamplePos")) z.startSamplePos = parseInt<std::uint64_t>(*s).value_or(0u);
            if (auto e = zone->attr("endSamplePos")) z.endSamplePos = parseInt<std::uint64_t>(*e).value_or(0u);
        }
        z.reversed = patch.sampleReversed;
        if (patch.samplePath.empty() && !z.fileName.empty()) patch.samplePath = z.fileName;
        patch.sampleZones.push_back(std::move(z));
    }
}

ImportedPatchSummary parseSoundPatchSummary(const XmlNode& soundNode) {
    ImportedPatchSummary patch;
    if (auto name = soundNode.attr("name")) patch.name = std::string(*name);
    if (auto mode = soundNode.attr("mode")) patch.mode = std::string(*mode);
    if (auto poly = soundNode.attr("polyphonic")) patch.polyphonic = std::string(*poly);
    if (auto lpfM = soundNode.attr("lpfMode")) patch.lpfMode = std::string(*lpfM);
    if (auto hpfM = soundNode.attr("hpfMode")) patch.hpfMode = std::string(*hpfM);
    if (auto mfx = soundNode.attr("modFXType")) patch.modFxType = std::string(*mfx);

    if (const auto* osc1 = soundNode.firstChild("osc1")) {
        if (auto type = osc1->attr("type")) patch.osc1Type = std::string(*type);
        if (auto fileName = osc1->attr("fileName")) patch.samplePath = std::string(*fileName);
        if (auto tr = osc1->attr("transpose")) patch.osc1Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc1->attr("cents")) patch.osc1Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto lm = osc1->attr("loopMode")) patch.sampleLoopMode = std::string(*lm);
        if (auto rv = osc1->attr("reversed")) patch.sampleReversed = (*rv == "1" || *rv == "true");
        if (auto ts = osc1->attr("timeStretchEnable")) patch.timeStretchEnable = (*ts == "1" || *ts == "true");
        if (const auto* ranges = osc1->firstChild("sampleRanges")) parseSampleRangesNode(*ranges, patch);
    }
    if (const auto* osc2 = soundNode.firstChild("osc2")) {
        if (auto type = osc2->attr("type")) patch.osc2Type = std::string(*type);
        if (auto tr = osc2->attr("transpose")) patch.osc2Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc2->attr("cents")) patch.osc2Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto sy = osc2->attr("oscillatorSync")) patch.osc2Sync = (*sy == "1" || *sy == "true");
    }
    if (const auto* uni = soundNode.firstChild("unison")) {
        if (auto n = uni->attr("num")) patch.unison.num = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*n).value_or(1), 1, 8));
        if (auto d = uni->attr("detune")) patch.unison.detune = static_cast<std::int8_t>(std::clamp(parseInt<int>(*d).value_or(8), 0, 50));
        if (auto s = uni->attr("stereoSpread")) patch.unison.stereoSpread = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 50));
    }
    if (const auto* arp = soundNode.firstChild("arpeggiator")) {
        if (auto m = arp->attr("mode")) patch.arpeggiator.mode = std::string(*m);
        if (auto o = arp->attr("numOctaves")) patch.arpeggiator.numOctaves = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*o).value_or(1), 1, 4));
    }
    if (const auto* cables = soundNode.firstChild("patchCables")) {
        for (const auto& c : cables->children) {
            if (c.name != "patchCable") continue;
            ImportedPatchCable pc{};
            if (auto s = c.attr("source")) pc.source = std::string(*s);
            if (auto d = c.attr("destination")) pc.destination = std::string(*d);
            if (auto a = c.attr("amount")) pc.amount = parseOfficialParamInt32(*a).value_or(0);
            if (!pc.source.empty() && !pc.destination.empty()) patch.patchCables.push_back(std::move(pc));
        }
    }
    if (const auto* params = soundNode.firstChild("defaultParams")) parseDefaultParamsNode(*params, patch);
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
        } else if (inst.name == "midiChannel") {
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
            ImportedPatchSummary patch;
            patch.name = std::string(inst.attr("name").value_or("MIDI"));
            patch.mode = "midi";
            patch.midiChannel = static_cast<std::uint8_t>(
                std::clamp(parseInt<int>(inst.attr("channel").value_or("1")).value_or(1), 1, 16));
            builders.push_back({*tid, core::TrackKind::Midi, patch.name, std::move(patch), {}});
        } else if (inst.name == "cvChannel") {
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
            ImportedPatchSummary patch;
            patch.name = std::string(inst.attr("name").value_or("CV"));
            patch.mode = "cv";
            patch.cvChannel = static_cast<std::uint8_t>(
                std::clamp(parseInt<int>(inst.attr("channel").value_or("1")).value_or(1), 1, 2));
            builders.push_back({*tid, core::TrackKind::Cv, patch.name, std::move(patch), {}});
        } else if (inst.name == "audioTrack") {
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
            ImportedPatchSummary patch;
            patch.name = std::string(inst.attr("name").value_or("AUDIO"));
            patch.mode = "audio";
            if (auto fn = inst.attr("fileName")) patch.samplePath = std::string(*fn);
            builders.push_back({*tid, core::TrackKind::Audio, patch.name, std::move(patch), {}});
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

        if (it->kind == core::TrackKind::Kit) {
            auto kc = parseKitClipNode(clipNode, *cid, *loopLen, nextNoteId, diagnostics);
            if (!kc) return std::unexpected(kc.error());
            it->clips.push_back(std::move(*kc));
        } else {
            auto sc = parseSynthClipNode(clipNode, *cid, *loopLen, nextNoteId, diagnostics);
            if (!sc) return std::unexpected(sc.error());
            it->clips.push_back(std::move(*sc));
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

ImportedSongMeta parseSongMeta(const XmlNode& root) noexcept {
    ImportedSongMeta meta{};
    if (auto sw = root.attr("swingAmount")) {
        meta.swingAmount = static_cast<std::int8_t>(std::clamp(parseInt<int>(*sw).value_or(0), -49, 49));
    }
    if (auto si = root.attr("swingInterval")) {
        meta.swingInterval = static_cast<std::uint32_t>(std::clamp(parseInt<int>(*si).value_or(6), 1, 96));
    }
    if (auto rn = root.attr("rootNote")) {
        meta.rootNote = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*rn).value_or(0), 0, 11));
    }
    if (auto ik = root.attr("inKeyMode")) {
        meta.inKeyMode = (*ik == "1" || *ik == "true");
    }
    if (const auto* modeNotes = root.firstChild("modeNotes")) {
        std::uint16_t mask = 0u;
        for (const auto& ch : modeNotes->children) {
            if (auto valAttr = ch.attr("value")) {
                if (auto deg = parseInt<int>(*valAttr); deg && *deg >= 0 && *deg < 12) {
                    mask |= static_cast<std::uint16_t>(1u << *deg);
                }
            }
        }
        if (mask != 0u) meta.scaleMask = mask;
    }
    return meta;
}

std::uint16_t parseSongBpm(const XmlNode& root) noexcept {
    if (auto tpttAttr = root.attr("timePerTimerTick")) {
        if (auto tpttInt = parseInt<std::uint64_t>(*tpttAttr); tpttInt && *tpttInt > 0u) {
            double tptt = static_cast<double>(*tpttInt);
            if (auto fracAttr = root.attr("timerTickFraction")) {
                if (auto frac = parseInt<std::uint64_t>(*fracAttr)) {
                    tptt += static_cast<double>(*frac) / 4294967296.0;
                }
            }
            // Official 4.x Song::setBPM: timePerTimerTick = 110250 / (bpm * 2^insideWorldTickMagnitude)
            double bpm = 110250.0 / tptt;
            if (auto magAttr = root.attr("insideWorldTickMagnitude")) {
                if (auto mag = parseInt<int>(*magAttr)) {
                    const int clampedMag = std::clamp(*mag, -4, 4);
                    if (clampedMag > 0) bpm /= static_cast<double>(1u << clampedMag);
                    else if (clampedMag < 0) bpm *= static_cast<double>(1u << (-clampedMag));
                }
            }
            const auto rounded = static_cast<std::uint64_t>(bpm + 0.5);
            return static_cast<std::uint16_t>(std::clamp<std::uint64_t>(rounded, 20ULL, 300ULL));
        }
    }
    return 120u;
}

} // namespace

std::expected<ImportedSong, ImportError> importOfficialSongXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxInputBytes) return std::unexpected(ImportError::InputTooLarge);
    auto root = detail::parseXmlDocument(xmlBytes);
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
        parseSongBpm(*root),
        parseSongMeta(*root)};
}

std::expected<ImportedSynthPreset, ImportError> importOfficialSynthPresetXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxInputBytes) return std::unexpected(ImportError::InputTooLarge);
    auto root = detail::parseXmlDocument(xmlBytes);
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
    auto root = detail::parseXmlDocument(xmlBytes);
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
