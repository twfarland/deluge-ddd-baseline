// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_exporter.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace deluge::adapters::persistence {
namespace {

bool appendStr(std::string& out, std::string_view sv, std::size_t maxBytes) {
    if (sv.size() > maxBytes || out.size() > maxBytes - sv.size()) return false;
    out.append(sv);
    return true;
}

bool appendEscaped(std::string& out, std::string_view raw, std::size_t maxBytes) {
    for (char c : raw) {
        std::string_view piece;
        switch (c) {
            case '&': piece = "&amp;"; break;
            case '<': piece = "&lt;"; break;
            case '>': piece = "&gt;"; break;
            case '"': piece = "&quot;"; break;
            case '\'': piece = "&apos;"; break;
            default: {
                if (out.size() + 1 > maxBytes) return false;
                out.push_back(c);
                continue;
            }
        }
        if (!appendStr(out, piece, maxBytes)) return false;
    }
    return true;
}

void appendHexU32(std::string& out, std::uint32_t v) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out.push_back(kHex[(v >> static_cast<unsigned>(shift)) & 0xFu]);
    }
}

void appendHexU8(std::string& out, std::uint8_t v) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    out.push_back(kHex[(v >> 4u) & 0xFu]);
    out.push_back(kHex[v & 0xFu]);
}

bool appendNoteDataWithLift(
    std::string& out,
    std::span<const core::Note> notes,
    core::TickDuration loopLength,
    std::size_t maxBytes) {
    if (!appendStr(out, "0x", maxBytes)) return false;
    for (const auto& note : notes) {
        if (out.size() + 22 > maxBytes) return false;
        const std::uint32_t pos = note.onset().value();
        std::uint32_t len = loopLength.value();
        const auto art = note.articulation();
        if (const auto* fg = std::get_if<core::FiniteGate>(&art)) {
            len = fg->duration.value();
        }
        const std::uint8_t vel = note.velocity().value();
        constexpr std::uint8_t kDefaultLift = 0x40u;
        const std::uint8_t prob = encodeOfficialConditionByte(note.condition());
        appendHexU32(out, pos);
        appendHexU32(out, len);
        appendHexU8(out, vel);
        appendHexU8(out, kDefaultLift);
        appendHexU8(out, prob);
    }
    return true;
}

bool appendOptAttr(
    std::string& out, std::string_view key, const std::optional<std::int32_t>& val, std::size_t maxBytes) {
    if (!val) return true;
    return appendStr(out, " ", maxBytes) && appendStr(out, key, maxBytes) &&
           appendStr(out, "=\"", maxBytes) && appendStr(out, std::to_string(*val), maxBytes) &&
           appendStr(out, "\"", maxBytes);
}

bool appendSoundExtensions(
    std::string& out, const ImportedPatchSummary& patch, std::string_view indent, std::size_t maxBytes) {
    if (!patch.osc2Type.empty() || patch.osc2Sync) {
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  <osc2", maxBytes)) return false;
        if (!patch.osc2Type.empty() && (!appendStr(out, " type=\"", maxBytes) || !appendEscaped(out, patch.osc2Type, maxBytes) || !appendStr(out, "\"", maxBytes))) return false;
        if (patch.osc2Sync && !appendStr(out, " oscillatorSync=\"1\"", maxBytes)) return false;
        if (!appendStr(out, " />\n", maxBytes)) return false;
    }
    if (patch.unison.num > 1u) {
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  <unison num=\"", maxBytes) ||
            !appendStr(out, std::to_string(patch.unison.num), maxBytes) || !appendStr(out, "\" detune=\"", maxBytes) ||
            !appendStr(out, std::to_string(patch.unison.detune), maxBytes) || !appendStr(out, "\" stereoSpread=\"", maxBytes) ||
            !appendStr(out, std::to_string(patch.unison.stereoSpread), maxBytes) || !appendStr(out, "\" />\n", maxBytes)) return false;
    }
    if (!patch.arpeggiator.mode.empty() && patch.arpeggiator.mode != "off") {
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  <arpeggiator mode=\"", maxBytes) ||
            !appendEscaped(out, patch.arpeggiator.mode, maxBytes) || !appendStr(out, "\" numOctaves=\"", maxBytes) ||
            !appendStr(out, std::to_string(patch.arpeggiator.numOctaves), maxBytes) || !appendStr(out, "\" />\n", maxBytes)) return false;
    }
    if (!patch.patchCables.empty()) {
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  <patchCables>\n", maxBytes)) return false;
        for (const auto& pc : patch.patchCables) {
            if (!appendStr(out, indent, maxBytes) || !appendStr(out, "    <patchCable source=\"", maxBytes) ||
                !appendEscaped(out, pc.source, maxBytes) || !appendStr(out, "\" destination=\"", maxBytes) ||
                !appendEscaped(out, pc.destination, maxBytes) || !appendStr(out, "\" amount=\"", maxBytes) ||
                !appendStr(out, std::to_string(pc.amount), maxBytes) || !appendStr(out, "\" />\n", maxBytes)) return false;
        }
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  </patchCables>\n", maxBytes)) return false;
    }
    return true;
}

bool appendSoundBody(
    std::string& out,
    const ImportedPatchSummary& patch,
    std::string_view indent,
    std::size_t maxBytes) {
    if (!appendStr(out, indent, maxBytes) || !appendStr(out, "<sound name=\"", maxBytes) ||
        !appendEscaped(out, patch.name, maxBytes) || !appendStr(out, "\"", maxBytes)) return false;
    if (!patch.mode.empty() && (!appendStr(out, " mode=\"", maxBytes) || !appendEscaped(out, patch.mode, maxBytes) || !appendStr(out, "\"", maxBytes))) return false;
    if (!patch.lpfMode.empty() && (!appendStr(out, " lpfMode=\"", maxBytes) || !appendEscaped(out, patch.lpfMode, maxBytes) || !appendStr(out, "\"", maxBytes))) return false;
    if (!appendStr(out, ">\n", maxBytes)) return false;
    if (!patch.osc1Type.empty() || !patch.samplePath.empty()) {
        if (!appendStr(out, indent, maxBytes) || !appendStr(out, "  <osc1", maxBytes)) return false;
        if (!patch.osc1Type.empty() && (!appendStr(out, " type=\"", maxBytes) || !appendEscaped(out, patch.osc1Type, maxBytes) || !appendStr(out, "\"", maxBytes))) return false;
        if (!patch.samplePath.empty() && (!appendStr(out, " fileName=\"", maxBytes) || !appendEscaped(out, patch.samplePath, maxBytes) || !appendStr(out, "\"", maxBytes))) return false;
        if (patch.sampleReversed && !appendStr(out, " reversed=\"1\"", maxBytes)) return false;
        if (!appendStr(out, " />\n", maxBytes)) return false;
    }
    if (!appendSoundExtensions(out, patch, indent, maxBytes)) return false;
    if (!appendStr(out, indent, maxBytes) ||
        !appendStr(out, "  <defaultParams env1Attack=\"", maxBytes) || !appendStr(out, std::to_string(patch.attack), maxBytes) ||
        !appendStr(out, "\" env1Decay=\"", maxBytes) || !appendStr(out, std::to_string(patch.decay), maxBytes) ||
        !appendStr(out, "\" env1Sustain=\"", maxBytes) || !appendStr(out, std::to_string(patch.sustain), maxBytes) ||
        !appendStr(out, "\" env1Release=\"", maxBytes) || !appendStr(out, std::to_string(patch.release), maxBytes) ||
        !appendStr(out, "\"", maxBytes) ||
        !appendOptAttr(out, "lpfFrequency", patch.lpfFrequency, maxBytes) ||
        !appendOptAttr(out, "lpfResonance", patch.lpfResonance, maxBytes) ||
        !appendOptAttr(out, "hpfFrequency", patch.hpfFrequency, maxBytes) ||
        !appendOptAttr(out, "portamento", patch.portamento, maxBytes) ||
        !appendOptAttr(out, "sidechainSend", patch.sidechainSend, maxBytes) ||
        !appendOptAttr(out, "volume", patch.volume, maxBytes) ||
        !appendOptAttr(out, "pan", patch.pan, maxBytes) ||
        !appendStr(out, " />\n", maxBytes)) return false;
    return appendStr(out, indent, maxBytes) && appendStr(out, "</sound>\n", maxBytes);
}

} // namespace

std::uint8_t encodeOfficialConditionByte(core::Condition condition) noexcept {
    if (std::holds_alternative<core::Always>(condition)) {
        return 20u;
    }
    if (const auto* fp = std::get_if<core::FreshPercent>(&condition)) {
        return static_cast<std::uint8_t>(fp->percent.value() / 5u);
    }
    if (const auto* lp = std::get_if<core::LatchedPercent>(&condition)) {
        return static_cast<std::uint8_t>(0x80u | (lp->percent.value() / 5u));
    }
    const auto& it = std::get<core::Iteration>(condition);
    unsigned offset = 0;
    for (unsigned m = 2; m < it.denominator(); ++m) {
        offset += m;
    }
    return static_cast<std::uint8_t>(21u + offset + (it.numerator() - 1u));
}

struct ClipExportRef final {
    std::size_t trackIndex;
    const core::ClipDefinition* clipDef;
    core::ClipId clipId;
    std::uint8_t sectionId;
};

std::expected<void, ExportError> validateSongExportInputs(
    const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches,
    const std::optional<core::Arrangement>& arrangement) {
    if (trackPatches.size() != project.tracks().size()) return std::unexpected(ExportError::PatchCountMismatch);

    std::set<std::string_view> seenNames;
    for (const auto& patch : trackPatches) {
        if (patch.name.empty()) return std::unexpected(ExportError::InvalidPatchName);
        if (!seenNames.insert(patch.name).second) return std::unexpected(ExportError::DuplicatePatchName);
    }
    if (!arrangement.has_value()) return {};

    for (const auto& reg : arrangement->regions()) {
        bool valid = false;
        for (const auto& tr : project.tracks()) {
            if (tr.id() == reg.trackId) {
                for (const auto& cd : tr.clips()) {
                    if (core::clipIdOf(cd) == reg.clipId) { valid = true; break; }
                }
                break;
            }
        }
        if (!valid) return std::unexpected(ExportError::InvalidArrangement);
    }
    return {};
}

bool appendInstrumentsXml(
    std::string& out, const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches, std::size_t maxBytes) {
    if (!appendStr(out, "  <instruments>\n", maxBytes)) return false;
    for (std::size_t i = 0; i < project.tracks().size(); ++i) {
        const auto& tr = project.tracks()[i];
        const auto& patch = trackPatches[i];
        if (tr.kind() == core::TrackKind::Synth) {
            if (!appendSoundBody(out, patch, "    ", maxBytes)) return false;
        } else if (tr.kind() == core::TrackKind::Midi) {
            if (!appendStr(out, "    <midiChannel name=\"", maxBytes) || !appendEscaped(out, patch.name, maxBytes) ||
                !appendStr(out, "\" channel=\"", maxBytes) || !appendStr(out, std::to_string(patch.midiChannel.value_or(1u)), maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) return false;
        } else if (tr.kind() == core::TrackKind::Cv) {
            if (!appendStr(out, "    <cvChannel name=\"", maxBytes) || !appendEscaped(out, patch.name, maxBytes) ||
                !appendStr(out, "\" channel=\"", maxBytes) || !appendStr(out, std::to_string(patch.cvChannel.value_or(1u)), maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) return false;
        } else if (tr.kind() == core::TrackKind::Audio) {
            if (!appendStr(out, "    <audioTrack name=\"", maxBytes) || !appendEscaped(out, patch.name, maxBytes) ||
                !appendStr(out, "\" fileName=\"", maxBytes) || !appendEscaped(out, patch.samplePath, maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) return false;
        } else {
            if (!appendStr(out, "    <kit name=\"", maxBytes) ||
                !appendEscaped(out, patch.name, maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) {
                return false;
            }
        }
    }
    return appendStr(out, "  </instruments>\n", maxBytes);
}

bool appendSectionsXml(std::string& out, const core::Project& project, std::size_t maxBytes) {
    if (!appendStr(out, "  <sections>\n", maxBytes)) return false;
    for (const auto& sec : project.sections()) {
        const int repeatsAttr = (sec.maxRepeats() == 0u) ? -1 : static_cast<int>(sec.maxRepeats());
        if (!appendStr(out, "    <section id=\"", maxBytes) ||
            !appendStr(out, std::to_string(sec.id().value()), maxBytes) ||
            !appendStr(out, "\" numRepeats=\"", maxBytes) ||
            !appendStr(out, std::to_string(repeatsAttr), maxBytes) ||
            !appendStr(out, "\" />\n", maxBytes)) {
            return false;
        }
    }
    return appendStr(out, "  </sections>\n", maxBytes);
}

std::vector<ClipExportRef> collectOrderedClips(const core::Project& project) {
    std::vector<ClipExportRef> allClips;
    for (std::size_t ti = 0; ti < project.tracks().size(); ++ti) {
        for (const auto& cd : project.tracks()[ti].clips()) {
            const auto cid = core::clipIdOf(cd);
            std::uint8_t secId = 0;
            for (const auto& sec : project.sections()) {
                if (std::find(sec.clipIds().begin(), sec.clipIds().end(), cid) != sec.clipIds().end()) {
                    secId = sec.id().value();
                    break;
                }
            }
            allClips.push_back(ClipExportRef{ti, &cd, cid, secId});
        }
    }
    std::sort(allClips.begin(), allClips.end(),
              [](const ClipExportRef& a, const ClipExportRef& b) { return a.clipId.value() < b.clipId.value(); });
    return allClips;
}

bool appendClipNoteRowsXml(std::string& out, const core::ClipDefinition& def, std::size_t maxBytes) {
    if (!appendStr(out, "      <noteRows>\n", maxBytes)) return false;
    if (const auto* synth = std::get_if<core::SynthClip>(&def)) {
        std::map<std::int32_t, std::vector<core::Note>> byPitch;
        for (const auto& note : synth->clip.notes()) byPitch[note.pitch().value()].push_back(note);
        for (const auto& [yVal, rowNotes] : byPitch) {
            if (!appendStr(out, "        <noteRow y=\"", maxBytes) ||
                !appendStr(out, std::to_string(yVal), maxBytes) ||
                !appendStr(out, "\" noteDataWithLift=\"", maxBytes) ||
                !appendNoteDataWithLift(out, rowNotes, synth->clip.loopLength(), maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) {
                return false;
            }
        }
    } else {
        const auto& kit = std::get<core::KitClip>(def);
        for (const auto& row : kit.rows()) {
            if (!appendStr(out, "        <noteRow y=\"", maxBytes) ||
                !appendStr(out, std::to_string(row.triggerPitch().value()), maxBytes) ||
                !appendStr(out, "\" length=\"", maxBytes) ||
                !appendStr(out, std::to_string(row.loopLength().value()), maxBytes) ||
                !appendStr(out, "\" noteDataWithLift=\"", maxBytes) ||
                !appendNoteDataWithLift(out, row.notes(), row.loopLength(), maxBytes) ||
                !appendStr(out, "\" />\n", maxBytes)) {
                return false;
            }
        }
    }
    return appendStr(out, "      </noteRows>\n", maxBytes);
}

bool appendSessionClipsXml(
    std::string& out, const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches, std::size_t maxBytes) {
    if (!appendStr(out, "  <sessionClips>\n", maxBytes)) return false;
    for (const auto& ref : collectOrderedClips(project)) {
        const auto& patch = trackPatches[ref.trackIndex];
        const auto loopLen = core::clipLoopLengthOf(*ref.clipDef);
        if (!appendStr(out, "    <instrumentClip instrumentPresetName=\"", maxBytes) ||
            !appendEscaped(out, patch.name, maxBytes) ||
            !appendStr(out, "\" length=\"", maxBytes) ||
            !appendStr(out, std::to_string(loopLen.value()), maxBytes) ||
            !appendStr(out, "\" section=\"", maxBytes) ||
            !appendStr(out, std::to_string(ref.sectionId), maxBytes)) {
            return false;
        }
        if (patch.clipColourOffset != 0 &&
            (!appendStr(out, "\" colourOffset=\"", maxBytes) ||
             !appendStr(out, std::to_string(patch.clipColourOffset), maxBytes))) {
            return false;
        }
        if (patch.clipAffectEntire && !appendStr(out, "\" affectEntire=\"1", maxBytes)) {
            return false;
        }
        if (!appendStr(out, "\">\n", maxBytes)) {
            return false;
        }
        if (!patch.modKnobs.empty()) {
            if (!appendStr(out, "      <modKnobs>\n", maxBytes)) return false;
            for (const auto& mk : patch.modKnobs) {
                if (!appendStr(out, "        <modKnob controlsParam=\"", maxBytes) ||
                    !appendEscaped(out, mk.controlsParam, maxBytes) ||
                    !appendStr(out, "\" />\n", maxBytes)) return false;
            }
            if (!appendStr(out, "      </modKnobs>\n", maxBytes)) return false;
        }
        if (patch.hasClipOverride && patch.modKnobs.empty() && !appendStr(out, "      <params />\n", maxBytes)) {
            return false;
        }
        if (!appendClipNoteRowsXml(out, *ref.clipDef, maxBytes) ||
            !appendStr(out, "    </instrumentClip>\n", maxBytes)) {
            return false;
        }
    }
    return appendStr(out, "  </sessionClips>\n", maxBytes);
}

bool appendArrangementXml(std::string& out, const core::Arrangement& arrangement, std::size_t maxBytes) {
    if (!appendStr(out, "  <arrangement>\n", maxBytes)) return false;
    for (const auto& reg : arrangement.regions()) {
        if (!appendStr(out, "    <region id=\"", maxBytes) ||
            !appendStr(out, std::to_string(reg.id.value()), maxBytes) ||
            !appendStr(out, "\" trackId=\"", maxBytes) ||
            !appendStr(out, std::to_string(reg.trackId.value()), maxBytes) ||
            !appendStr(out, "\" clipId=\"", maxBytes) ||
            !appendStr(out, std::to_string(reg.clipId.value()), maxBytes) ||
            !appendStr(out, "\" start=\"", maxBytes) ||
            !appendStr(out, std::to_string(reg.start.value()), maxBytes) ||
            !appendStr(out, "\" length=\"", maxBytes) ||
            !appendStr(out, std::to_string(reg.length.value()), maxBytes) ||
            !appendStr(out, "\" />\n", maxBytes)) {
            return false;
        }
    }
    return appendStr(out, "  </arrangement>\n", maxBytes);
}

std::expected<std::string, ExportError> exportOfficialSongXml(
    const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches,
    const std::optional<core::Arrangement>& arrangement,
    std::string_view firmwareVersion,
    std::size_t maxOutputBytes) {
    if (auto valid = validateSongExportInputs(project, trackPatches, arrangement); !valid) {
        return std::unexpected(valid.error());
    }
    std::string out;
    if (!appendStr(out, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<song firmwareVersion=\"", maxOutputBytes) ||
        !appendEscaped(out, firmwareVersion, maxOutputBytes) ||
        !appendStr(out, "\">\n", maxOutputBytes) ||
        !appendInstrumentsXml(out, project, trackPatches, maxOutputBytes) ||
        !appendSectionsXml(out, project, maxOutputBytes) ||
        !appendSessionClipsXml(out, project, trackPatches, maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    if (arrangement.has_value() && !appendArrangementXml(out, *arrangement, maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    if (!appendStr(out, "</song>\n", maxOutputBytes)) return std::unexpected(ExportError::ByteLimit);
    return out;
}

std::expected<std::string, ExportError> exportOfficialSynthPresetXml(
    const ImportedPatchSummary& patch,
    std::string_view firmwareVersion,
    std::size_t maxOutputBytes) {
    if (patch.name.empty()) return std::unexpected(ExportError::InvalidPatchName);
    std::string out;
    if (!appendStr(out, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<sound firmwareVersion=\"", maxOutputBytes) ||
        !appendEscaped(out, firmwareVersion, maxOutputBytes) ||
        !appendStr(out, "\" name=\"", maxOutputBytes) ||
        !appendEscaped(out, patch.name, maxOutputBytes) ||
        !appendStr(out, "\">\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    if (!patch.osc1Type.empty()) {
        if (!appendStr(out, "  <osc1 type=\"", maxOutputBytes) ||
            !appendEscaped(out, patch.osc1Type, maxOutputBytes) ||
            !appendStr(out, "\" />\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
    }
    if (!appendStr(out, "  <defaultParams env1Attack=\"", maxOutputBytes) ||
        !appendStr(out, std::to_string(patch.attack), maxOutputBytes) ||
        !appendStr(out, "\" env1Decay=\"", maxOutputBytes) ||
        !appendStr(out, std::to_string(patch.decay), maxOutputBytes) ||
        !appendStr(out, "\" env1Sustain=\"", maxOutputBytes) ||
        !appendStr(out, std::to_string(patch.sustain), maxOutputBytes) ||
        !appendStr(out, "\" env1Release=\"", maxOutputBytes) ||
        !appendStr(out, std::to_string(patch.release), maxOutputBytes) ||
        !appendStr(out, "\" />\n</sound>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    return out;
}

std::expected<std::string, ExportError> exportOfficialKitPresetXml(
    std::span<const ImportedPatchSummary> drumPatches,
    std::string_view firmwareVersion,
    std::size_t maxOutputBytes) {
    for (const auto& patch : drumPatches) {
        if (patch.name.empty()) return std::unexpected(ExportError::InvalidPatchName);
    }
    std::string out;
    if (!appendStr(out, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kit firmwareVersion=\"", maxOutputBytes) ||
        !appendEscaped(out, firmwareVersion, maxOutputBytes) ||
        !appendStr(out, "\">\n  <soundSources>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    for (const auto& patch : drumPatches) {
        if (!appendSoundBody(out, patch, "    ", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
    }
    if (!appendStr(out, "  </soundSources>\n</kit>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    return out;
}

} // namespace deluge::adapters::persistence
