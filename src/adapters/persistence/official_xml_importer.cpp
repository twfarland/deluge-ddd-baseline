// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include "mini_xml_parser.hpp"
#include "official_xml_patch_parser.hpp"
#include "official_xml_song_meta.hpp"
#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace deluge::adapters::persistence {
namespace {

using detail::XmlNode;
using detail::checkFirmwareVersion;
using detail::decodeOfficialConditionByte;
using detail::parseArrangementSection;
using detail::parseClipExtensions;
using detail::parseHexU32;
using detail::parseInt;
using detail::parseKitPatchSummary;
using detail::parseSongBpm;
using detail::parseSongMeta;
using detail::parseSoundPatchSummary;
using detail::parseXmlNotesList;
using detail::scanCommunityAttributesAndChildren;
constexpr std::size_t kMaxInputBytes = 4u * 1024u * 1024u;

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
        if (!cond || *pos >= loopLength.value()) continue;
        const std::uint32_t clampedVel = std::clamp<std::uint32_t>(*vel, 1u, 127u);
        const std::uint32_t clampedLen = std::max<std::uint32_t>(1u, *len);
        auto nid = core::NoteId::create(nextNoteId++);
        auto tickPos = core::TickPosition::create(*pos);
        auto velocity = core::Velocity::create(clampedVel);
        if (!nid || !tickPos || !velocity) return std::unexpected(ImportError::DomainValidationFailed);
        core::Articulation art = core::SustainedLoop{};
        if (!(*pos == 0u && clampedLen >= loopLength.value())) {
            auto dur = core::TickDuration::create(std::min<std::uint32_t>(clampedLen, loopLength.value()));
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
    std::string presetFolder{};
    std::optional<int> presetSlot{};
    int presetSubSlot{-1};
    std::optional<int> rawMidiChannel{};
    int midiSuffix{-1};
    std::optional<int> rawCvChannel{};
};

bool clipLooksLikeKit(const XmlNode& clipNode) noexcept {
    if (clipNode.firstChild("kitParams") || clipNode.firstChild("kit")) return true;
    if (auto f = clipNode.prop("instrumentPresetFolder"); f && *f == "KITS") return true;
    if (const auto* rows = clipNode.firstChild("noteRows")) {
        for (const auto& r : rows->children) {
            if (r.name == "noteRow" && (r.prop("drumIndex") || !r.prop("y"))) return true;
        }
    }
    return false;
}

void appendUniqueNotes(std::vector<core::Note>& dst, std::vector<core::Note>&& src) {
    for (auto& n : src) {
        const bool dup = std::any_of(dst.begin(), dst.end(), [&](const core::Note& ex) {
            return ex.onset() == n.onset() && ex.pitch() == n.pitch();
        });
        if (!dup) dst.push_back(std::move(n));
    }
}

std::expected<TrackBuilder, ImportError> buildTrackFromInstrumentNode(
    const XmlNode& inst, std::uint32_t& nextTrackId) {
    auto tid = core::TrackId::create(nextTrackId++);
    if (!tid) return std::unexpected(ImportError::DomainValidationFailed);
    const std::string folder(inst.prop("presetFolder").value_or(""));
    const auto slot = inst.prop("presetSlot") ? parseInt<int>(*inst.prop("presetSlot")) : std::nullopt;
    const int subSlot = parseInt<int>(inst.prop("presetSubSlot").value_or("-1")).value_or(-1);
    if (inst.name == "sound") {
        auto patch = parseSoundPatchSummary(inst);
        if (patch.name.empty()) patch.name = "Sound" + std::to_string(tid->value());
        return TrackBuilder{*tid, core::TrackKind::Synth, patch.name, std::move(patch), {}, folder, slot, subSlot};
    }
    if (inst.name == "kit") {
        auto patch = parseKitPatchSummary(inst);
        if (patch.name.empty()) patch.name = "Kit" + std::to_string(tid->value());
        return TrackBuilder{*tid, core::TrackKind::Kit, patch.name, std::move(patch), {}, folder, slot, subSlot};
    }
    if (inst.name == "midiChannel") {
        ImportedPatchSummary patch;
        const int rawCh = parseInt<int>(inst.prop("channel").value_or("1")).value_or(1);
        const int suf = parseInt<int>(inst.prop("suffix").value_or("-1")).value_or(-1);
        patch.name = std::string(inst.prop("name").value_or("MIDI" + std::to_string(tid->value())));
        patch.mode = "midi";
        patch.midiChannel = static_cast<std::uint8_t>(std::clamp(rawCh, 1, 16));
        return TrackBuilder{*tid, core::TrackKind::Midi, patch.name, std::move(patch), {}, {}, std::nullopt, -1, rawCh, suf};
    }
    if (inst.name == "cvChannel") {
        ImportedPatchSummary patch;
        const int rawCh = parseInt<int>(inst.prop("channel").value_or("1")).value_or(1);
        patch.name = std::string(inst.prop("name").value_or("CV" + std::to_string(tid->value())));
        patch.mode = "cv";
        patch.cvChannel = static_cast<std::uint8_t>(std::clamp(rawCh, 1, 2));
        return TrackBuilder{*tid, core::TrackKind::Cv, patch.name, std::move(patch), {}, {}, std::nullopt, -1, std::nullopt, -1, rawCh};
    }
    ImportedPatchSummary patch;
    patch.name = std::string(inst.prop("name").value_or("AUDIO" + std::to_string(tid->value())));
    patch.mode = "audio";
    if (auto fn = inst.prop("fileName")) patch.samplePath = std::string(*fn);
    return TrackBuilder{*tid, core::TrackKind::Audio, patch.name, std::move(patch), {}};
}

struct SectionSpec final {
    core::SectionId id;
    std::uint16_t maxRepeats;
    std::vector<core::ClipId> clipIds;
};

std::expected<std::vector<TrackBuilder>, ImportError> parseInstrumentsSection(
    const XmlNode& root, std::uint32_t& nextTrackId, std::vector<ImportDiagnostic>& diagnostics) {
    std::vector<TrackBuilder> builders;
    const auto* instruments = root.firstChild("instruments");
    if (!instruments) return builders;

    for (const auto& inst : instruments->children) {
        scanCommunityAttributesAndChildren(inst, diagnostics);
        if (inst.name != "sound" && inst.name != "kit" && inst.name != "midiChannel" &&
            inst.name != "cvChannel" && inst.name != "audioTrack") {
            continue;
        }
        auto tb = buildTrackFromInstrumentNode(inst, nextTrackId);
        if (!tb) return std::unexpected(tb.error());
        builders.push_back(std::move(*tb));
    }
    return builders;
}

std::expected<std::vector<SectionSpec>, ImportError> parseSectionsList(const XmlNode& root) {
    std::vector<SectionSpec> specs;
    const auto* sectionsNode = root.firstChild("sections");
    if (!sectionsNode) return specs;

    for (const auto& sec : sectionsNode->children) {
        if (sec.name != "section") continue;
        auto idInt = parseInt<int>(sec.prop("id").value_or(""));
        auto repInt = parseInt<int>(sec.prop("numRepeats").value_or("-1"));
        if (!idInt || !repInt || *repInt > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(ImportError::InvalidAttributeValue);
        }
        auto sid = core::SectionId::create(*idInt);
        if (!sid) return std::unexpected(ImportError::DomainValidationFailed);
        const std::uint16_t maxRep = (*repInt <= 0) ? 0u : static_cast<std::uint16_t>(*repInt);
        if (std::none_of(specs.begin(), specs.end(), [&](const SectionSpec& s) { return s.id == *sid; })) {
            specs.push_back({*sid, maxRep, {}});
        }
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
            const auto yStr = rowNode.prop("y");
            if (!yStr) return std::unexpected(ImportError::InvalidAttributeValue);
            const auto yInt = parseInt<std::int32_t>(*yStr);
            if (!yInt) return std::unexpected(ImportError::InvalidAttributeValue);
            if (*yInt < 0 || *yInt > 127) continue;
            auto pitch = core::Pitch::create(*yInt);
            if (!pitch) return std::unexpected(ImportError::DomainValidationFailed);
            if (auto hex = rowNode.prop("noteDataWithLift")) {
                auto parsed = parseOfficialNoteHex(*hex, 22u, *pitch, loopLen, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                appendUniqueNotes(clipNotes, std::move(*parsed));
            } else if (auto hex20 = rowNode.prop("noteData")) {
                auto parsed = parseOfficialNoteHex(*hex20, 20u, *pitch, loopLen, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                appendUniqueNotes(clipNotes, std::move(*parsed));
            } else if (const auto* notesNode = rowNode.firstChild("notes")) {
                appendUniqueNotes(clipNotes, parseXmlNotesList(*notesNode, *pitch, loopLen, nextNoteId));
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
            const auto rowLenVal = rowNode.prop("length")
                                       ? parseInt<std::uint32_t>(*rowNode.prop("length"))
                                       : std::optional<std::uint32_t>(loopLen.value());
            if (!rowLenVal) return std::unexpected(ImportError::InvalidAttributeValue);
            auto rowLoop = core::TickDuration::create(std::max<std::uint32_t>(1u, *rowLenVal));
            auto rid = core::DrumRowId::create(nextRowId++);
            if (!rowLoop || !rid) return std::unexpected(ImportError::DomainValidationFailed);

            std::int32_t yVal = static_cast<std::int32_t>(35u + rid->value());
            if (auto dAttr = rowNode.prop("drumIndex")) {
                if (auto di = parseInt<std::int32_t>(*dAttr)) yVal = std::clamp<std::int32_t>(36 + *di, 0, 127);
            }
            if (auto yAttr = rowNode.prop("y")) {
                auto parsedY = parseInt<std::int32_t>(*yAttr);
                if (!parsedY) return std::unexpected(ImportError::InvalidAttributeValue);
                if (*parsedY < 0 || *parsedY > 127) continue;
                yVal = *parsedY;
            }
            patch.noteRowMuted.push_back(rowNode.prop("muted").value_or("0") == "1");
            patch.noteRowColourOffsets.push_back(static_cast<std::int8_t>(
                std::clamp(parseInt<int>(rowNode.prop("colourOffset").value_or("0")).value_or(0), -120, 120)));
            auto pitch = core::Pitch::create(yVal);
            if (!pitch) return std::unexpected(ImportError::DomainValidationFailed);

            std::vector<core::Note> rowNotes;
            if (auto hex = rowNode.prop("noteDataWithLift")) {
                auto parsed = parseOfficialNoteHex(*hex, 22u, *pitch, *rowLoop, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                appendUniqueNotes(rowNotes, std::move(*parsed));
            } else if (auto hex20 = rowNode.prop("noteData")) {
                auto parsed = parseOfficialNoteHex(*hex20, 20u, *pitch, *rowLoop, nextNoteId, diagnostics);
                if (!parsed) return std::unexpected(parsed.error());
                appendUniqueNotes(rowNotes, std::move(*parsed));
            } else if (const auto* notesNode = rowNode.firstChild("notes")) {
                appendUniqueNotes(rowNotes, parseXmlNotesList(*notesNode, *pitch, *rowLoop, nextNoteId));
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

TrackBuilder* resolveExternalClipTrack(
    const XmlNode& clipNode,
    std::vector<TrackBuilder>& trackBuilders,
    std::uint32_t& nextTrackId) {
    if (auto mCh = clipNode.prop("midiChannel")) {
        if (auto ch = parseInt<int>(*mCh)) {
            const int suf = parseInt<int>(clipNode.prop("midiChannelSuffix").value_or("-1")).value_or(-1);
            for (auto& tb : trackBuilders) {
                if (tb.kind == core::TrackKind::Midi && tb.rawMidiChannel == ch && tb.midiSuffix == suf) return &tb;
            }
            for (auto& tb : trackBuilders) {
                if (tb.kind == core::TrackKind::Midi && tb.rawMidiChannel == ch) return &tb;
            }
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return nullptr;
            ImportedPatchSummary p;
            p.name = "MIDI" + std::to_string(tid->value());
            p.mode = "midi";
            p.midiChannel = static_cast<std::uint8_t>(std::clamp(*ch, 1, 16));
            trackBuilders.push_back(TrackBuilder{*tid, core::TrackKind::Midi, p.name, std::move(p), {}, {}, std::nullopt, -1, *ch, suf});
            return &trackBuilders.back();
        }
    }
    if (auto cCh = clipNode.prop("cvChannel")) {
        if (auto ch = parseInt<int>(*cCh)) {
            for (auto& tb : trackBuilders) if (tb.kind == core::TrackKind::Cv && tb.rawCvChannel == ch) return &tb;
            auto tid = core::TrackId::create(nextTrackId++);
            if (!tid) return nullptr;
            ImportedPatchSummary p;
            p.name = "CV" + std::to_string(tid->value());
            p.mode = "cv";
            p.cvChannel = static_cast<std::uint8_t>(std::clamp(*ch, 1, 2));
            trackBuilders.push_back(TrackBuilder{*tid, core::TrackKind::Cv, p.name, std::move(p), {}, {}, std::nullopt, -1, std::nullopt, -1, *ch});
            return &trackBuilders.back();
        }
    }
    return nullptr;
}

TrackBuilder* resolveClipTrack(
    const XmlNode& clipNode,
    std::vector<TrackBuilder>& trackBuilders,
    std::uint32_t& nextTrackId) {
    if (clipNode.name == "audioClip") {
        const auto tn = clipNode.prop("trackName").value_or(clipNode.prop("instrumentPresetName").value_or(""));
        for (auto& tb : trackBuilders) if (tb.name == tn) return &tb;
        return nullptr;
    }
    if (const auto* instRef = clipNode.firstChild("instrument")) {
        if (auto refId = instRef->prop("referToTrackId")) {
            if (auto idx = parseInt<std::size_t>(*refId); idx && *idx < trackBuilders.size()) {
                return &trackBuilders[*idx];
            }
        }
    }
    for (const char* tag : {"sound", "kit", "midiChannel", "cvChannel"}) {
        if (const auto* inlineInst = clipNode.firstChild(tag)) {
            if (auto tb = buildTrackFromInstrumentNode(*inlineInst, nextTrackId)) {
                if (!tb->presetSlot && clipNode.prop("instrumentPresetSlot")) {
                    tb->presetSlot = parseInt<int>(*clipNode.prop("instrumentPresetSlot"));
                    tb->presetSubSlot = parseInt<int>(clipNode.prop("instrumentPresetSubSlot").value_or("-1")).value_or(-1);
                }
                trackBuilders.push_back(std::move(*tb));
                return &trackBuilders.back();
            }
        }
    }
    const bool isKit = clipLooksLikeKit(clipNode);
    if (auto pName = clipNode.prop("instrumentPresetName"); pName && !pName->empty()) {
        if (auto pFolder = clipNode.prop("instrumentPresetFolder"); pFolder && !pFolder->empty()) {
            for (auto& tb : trackBuilders) {
                if (tb.name == *pName && tb.presetFolder == *pFolder) return &tb;
            }
        }
        for (auto& tb : trackBuilders) {
            if (tb.name == *pName && (tb.kind == core::TrackKind::Kit) == isKit) return &tb;
        }
        for (auto& tb : trackBuilders) if (tb.name == *pName) return &tb;
        return nullptr;
    }
    if (auto pSlot = clipNode.prop("instrumentPresetSlot")) {
        if (auto slot = parseInt<int>(*pSlot)) {
            const int sub = parseInt<int>(clipNode.prop("instrumentPresetSubSlot").value_or("-1")).value_or(-1);
            for (auto& tb : trackBuilders) {
                if (tb.presetSlot == slot && tb.presetSubSlot == sub && (tb.kind == core::TrackKind::Kit) == isKit) return &tb;
            }
            for (auto& tb : trackBuilders) {
                if (tb.presetSlot == slot && tb.presetSubSlot == sub) return &tb;
            }
        }
    }
    return resolveExternalClipTrack(clipNode, trackBuilders, nextTrackId);
}

std::expected<void, ImportError> parseSessionClips(
    const XmlNode& root,
    std::vector<TrackBuilder>& trackBuilders,
    std::uint32_t& nextTrackId,
    std::vector<SectionSpec>& sectionSpecs,
    std::vector<ImportDiagnostic>& diagnostics) {
    auto addClipToSection = [&](core::SectionId sid, const TrackBuilder& tb, core::ClipId cid) {
        auto itSec = std::find_if(sectionSpecs.begin(), sectionSpecs.end(), [&](const SectionSpec& s) { return s.id == sid; });
        if (itSec == sectionSpecs.end()) {
            sectionSpecs.push_back({sid, 0u, {cid}});
            return;
        }
        const bool trackAlreadyInSec = std::any_of(tb.clips.begin(), tb.clips.end(), [&](const core::ClipDefinition& cd) {
            const auto existingCid = core::clipIdOf(cd);
            return existingCid != cid &&
                   std::find(itSec->clipIds.begin(), itSec->clipIds.end(), existingCid) != itSec->clipIds.end();
        });
        if (!trackAlreadyInSec) itSec->clipIds.push_back(cid);
    };

    std::uint32_t nextClipId = 1;
    std::uint32_t nextNoteId = 1;
    const auto* clipsNode = root.firstChild("sessionClips");
    if (!clipsNode) clipsNode = root.firstChild("tracks");
    if (!clipsNode) return {};

    for (const auto& clipNode : clipsNode->children) {
        if (clipNode.name != "instrumentClip" && clipNode.name != "audioClip" && clipNode.name != "track") continue;
        scanCommunityAttributesAndChildren(clipNode, diagnostics);

        const auto lenStr = clipNode.prop("length").value_or(clipNode.prop("trackLength").value_or(""));
        const auto lenInt = parseInt<std::uint32_t>(lenStr);
        const auto secInt = parseInt<int>(clipNode.prop("section").value_or("0"));
        if (!lenInt || !secInt) return std::unexpected(ImportError::InvalidAttributeValue);
        auto loopLen = core::TickDuration::create(std::max<std::uint32_t>(1u, *lenInt));
        auto sid = core::SectionId::create(std::clamp(*secInt, 0, 11));
        auto cid = core::ClipId::create(nextClipId++);
        if (!loopLen || !sid || !cid) return std::unexpected(ImportError::DomainValidationFailed);

        auto* tb = resolveClipTrack(clipNode, trackBuilders, nextTrackId);
        if (!tb) return std::unexpected(ImportError::DomainValidationFailed);

        if (clipNode.name == "audioClip") {
            if (auto fp = clipNode.prop("filePath"); fp && tb->patch.samplePath.empty()) tb->patch.samplePath = std::string(*fp);
            parseClipExtensions(clipNode, tb->patch, diagnostics);
            auto emptyClip = core::Clip::create(*cid, *loopLen, {});
            if (!emptyClip) return std::unexpected(ImportError::DomainValidationFailed);
            tb->clips.push_back(core::SynthClip{std::move(*emptyClip)});
            addClipToSection(*sid, *tb, *cid);
            continue;
        }
        parseClipExtensions(clipNode, tb->patch, diagnostics);
        if (tb->kind == core::TrackKind::Kit) {
            auto kc = parseKitClipNode(clipNode, *cid, *loopLen, nextNoteId, tb->patch, diagnostics);
            if (!kc) return std::unexpected(kc.error());
            tb->clips.push_back(std::move(*kc));
        } else {
            auto sc = parseSynthClipNode(clipNode, *cid, *loopLen, nextNoteId, diagnostics);
            if (!sc) return std::unexpected(sc.error());
            tb->clips.push_back(std::move(*sc));
        }
        addClipToSection(*sid, *tb, *cid);
    }
    return {};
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

    std::uint32_t nextTrackId = 1u;
    auto trackBuilders = parseInstrumentsSection(*root, nextTrackId, diagnostics);
    if (!trackBuilders) return std::unexpected(trackBuilders.error());
    auto sectionSpecs = parseSectionsList(*root);
    if (!sectionSpecs) return std::unexpected(sectionSpecs.error());
    if (auto ok = parseSessionClips(*root, *trackBuilders, nextTrackId, *sectionSpecs, diagnostics); !ok) {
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
