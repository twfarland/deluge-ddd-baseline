// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include "mini_xml_parser.hpp"
#include "official_xml_patch_parser.hpp"
#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace deluge::adapters::persistence {
namespace {

using detail::XmlNode;
using detail::checkFirmwareVersion;
using detail::decodeOfficialConditionByte;
using detail::parseClipExtensions;
using detail::parseHexU32;
using detail::parseInt;
using detail::parseKitPatchSummary;
using detail::parseSoundPatchSummary;
using detail::scaleMaskForName;
using detail::scanCommunityAttributesAndChildren;
constexpr std::size_t kMaxInputBytes = 1024u * 1024u;

// Parses Official 4.x `noteDataWithLift` (22 hex chars/note) or legacy `noteData` (20 hex chars/note).
std::expected<std::vector<core::Note>, ImportError> parseOfficialNoteHex(
    std::string_view hexStr,
    std::size_t stride,
    core::Pitch pitch,
    core::TickDuration loopLength,
    std::uint32_t& nextNoteId,
    std::vector<ImportDiagnostic>& diagnostics) {
    if (!hexStr.starts_with("0x") && !hexStr.starts_with("0X")) return std::unexpected(ImportError::InvalidNoteHex);
    hexStr.remove_prefix(2);
    if (stride != 20u && stride != 22u) return std::unexpected(ImportError::InvalidNoteHex);
    if (hexStr.size() % stride != 0) return std::unexpected(ImportError::InvalidNoteHex);

    std::vector<core::Note> notes;
    const std::size_t count = hexStr.size() / stride;
    notes.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        const auto rec = hexStr.substr(i * stride, stride);
        const auto pos = parseHexU32(rec.substr(0, 8));
        const auto len = parseHexU32(rec.substr(8, 8));
        const auto vel = parseHexU32(rec.substr(16, 2));
        const auto prob = parseHexU32(rec.substr(stride == 22u ? 20 : 18, 2));
        if (!pos || !len || !vel || !prob) return std::unexpected(ImportError::InvalidNoteHex);
        if (stride == 22u && !parseHexU32(rec.substr(18, 2))) return std::unexpected(ImportError::InvalidNoteHex);
        auto cond = decodeOfficialConditionByte(static_cast<std::uint8_t>(*prob), diagnostics);
        if (!cond) continue;
        auto nid = core::NoteId::create(nextNoteId++);
        auto tickPos = core::TickPosition::create(*pos);
        auto velocity = core::Velocity::create(*vel);
        if (!nid || !tickPos || !velocity) return std::unexpected(ImportError::DomainValidationFailed);
        core::Articulation art = core::SustainedLoop{};
        if (!(*pos == 0 && *len == loopLength.value())) {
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
            auto patch = parseKitPatchSummary(inst);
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
                auto parsed = parseOfficialNoteHex(*hex, 22u, *pitch, loopLen, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                for (auto& n : *parsed) clipNotes.push_back(std::move(n));
            } else if (auto hex20 = rowNode.attr("noteData")) {
                auto parsed = parseOfficialNoteHex(*hex20, 20u, *pitch, loopLen, nextNoteId, diagnostics);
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
    ImportedPatchSummary& patch,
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
            if (auto dAttr = rowNode.attr("drumIndex")) {
                if (auto di = parseInt<std::int32_t>(*dAttr)) yVal = std::clamp<std::int32_t>(36 + *di, 0, 127);
            }
            if (auto yAttr = rowNode.attr("y")) {
                auto parsedY = parseInt<std::int32_t>(*yAttr);
                if (!parsedY) return std::unexpected(ImportError::InvalidAttributeValue);
                yVal = *parsedY;
            }
            patch.noteRowMuted.push_back(rowNode.attr("muted").value_or("0") == "1");
            patch.noteRowColourOffsets.push_back(static_cast<std::int8_t>(
                std::clamp(parseInt<int>(rowNode.attr("colourOffset").value_or("0")).value_or(0), -120, 120)));
            auto pitch = core::Pitch::create(yVal);
            if (!pitch) return std::unexpected(ImportError::DomainValidationFailed);

            std::vector<core::Note> rowNotes;
            if (auto hex = rowNode.attr("noteDataWithLift")) {
                auto parsed = parseOfficialNoteHex(*hex, 22u, *pitch, *rowLoop, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                rowNotes = std::move(*parsed);
            } else if (auto hex20 = rowNode.attr("noteData")) {
                auto parsed = parseOfficialNoteHex(*hex20, 20u, *pitch, *rowLoop, nextNoteId, diagnostics);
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
        if (clipNode.name != "instrumentClip" && clipNode.name != "audioClip") continue;
        scanCommunityAttributesAndChildren(clipNode, diagnostics);

        const auto lenInt = parseInt<std::uint32_t>(clipNode.attr("length").value_or(""));
        const auto secInt = parseInt<int>(clipNode.attr("section").value_or("0"));
        if (!lenInt || !secInt) return std::unexpected(ImportError::InvalidAttributeValue);
        auto loopLen = core::TickDuration::create(*lenInt);
        auto sid = core::SectionId::create(*secInt);
        auto cid = core::ClipId::create(nextClipId++);
        if (!loopLen || !sid || !cid) return std::unexpected(ImportError::DomainValidationFailed);

        const auto presetName = clipNode.name == "audioClip"
                                    ? clipNode.attr("trackName").value_or(clipNode.attr("instrumentPresetName").value_or(""))
                                    : clipNode.attr("instrumentPresetName").value_or("");
        auto it = std::find_if(trackBuilders.begin(), trackBuilders.end(),
                               [&](const TrackBuilder& tb) { return tb.name == presetName; });
        if (it == trackBuilders.end()) return std::unexpected(ImportError::DomainValidationFailed);

        if (clipNode.name == "audioClip") {
            if (auto fp = clipNode.attr("filePath"); fp && it->patch.samplePath.empty()) {
                it->patch.samplePath = std::string(*fp);
            }
            parseClipExtensions(clipNode, it->patch, diagnostics);
            auto emptyClip = core::Clip::create(*cid, *loopLen, {});
            if (!emptyClip) return std::unexpected(ImportError::DomainValidationFailed);
            it->clips.push_back(core::SynthClip{std::move(*emptyClip)});
            findOrAddSection(*sid).clipIds.push_back(*cid);
            continue;
        }

        parseClipExtensions(clipNode, it->patch, diagnostics);

        if (it->kind == core::TrackKind::Kit) {
            auto kc = parseKitClipNode(clipNode, *cid, *loopLen, nextNoteId, it->patch, diagnostics);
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

void collectClipInstanceRegions(
    const XmlNode& insts, const core::Project& project,
    std::uint32_t& autoRegionId, std::vector<core::ArrangementRegion>& regions) {
    std::size_t trackIdx = 0;
    for (const auto& inst : insts.children) {
        if (inst.name != "sound" && inst.name != "kit" && inst.name != "midiChannel" &&
            inst.name != "cvChannel" && inst.name != "audioTrack") {
            continue;
        }
        if (trackIdx < project.tracks().size()) {
            const auto& tr = project.tracks()[trackIdx];
            if (const auto* cis = inst.firstChild("clipInstances"); cis && !tr.clips().empty()) {
                const auto defaultCid = core::clipIdOf(tr.clips()[0]);
                for (const auto& ci : cis->children) {
                    if (ci.name != "clipInstance") continue;
                    const auto pos = parseInt<std::uint64_t>(ci.attr("pos").value_or(""));
                    const auto len = parseInt<std::uint32_t>(ci.attr("length").value_or(""));
                    if (!pos || !len || *len == 0u) continue;
                    auto rid = core::RegionId::create(autoRegionId++);
                    auto start = core::AbsoluteTick::create(*pos);
                    auto dur = core::TickDuration::create(*len);
                    if (rid && start && dur) {
                        regions.push_back(core::ArrangementRegion{*rid, tr.id(), defaultCid, *start, *dur});
                    }
                }
            }
        }
        ++trackIdx;
    }
}

std::expected<std::optional<core::Arrangement>, ImportError> parseArrangementSection(
    const XmlNode& root, const core::Project& project) {
    std::vector<core::ArrangementRegion> regions;
    std::uint32_t autoRegionId = 1;
    if (const auto* arrNode = root.firstChild("arrangement")) {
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
    } else if (const auto* insts = root.firstChild("instruments")) {
        collectClipInstanceRegions(*insts, project, autoRegionId, regions);
        if (regions.empty()) return std::optional<core::Arrangement>{};
    } else {
        return std::optional<core::Arrangement>{};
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
    } else if (auto key = root.attr("key")) {
        meta.rootNote = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*key).value_or(0), 0, 11));
    }
    if (auto ik = root.attr("inKeyMode")) meta.inKeyMode = (*ik == "1" || *ik == "true");
    if (auto sc = root.attr("scale")) {
        meta.scaleName = std::string(*sc);
        meta.scaleMask = scaleMaskForName(*sc);
    }
    if (auto xs = root.attr("xScroll")) meta.xScroll = parseInt<std::int32_t>(*xs).value_or(0);
    if (auto xz = root.attr("xZoom")) meta.xZoom = static_cast<std::uint32_t>(std::max(1, parseInt<int>(*xz).value_or(1)));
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
