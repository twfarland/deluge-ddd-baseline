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

bool appendSoundBody(
    std::string& out,
    const ImportedPatchSummary& patch,
    std::string_view indent,
    std::size_t maxBytes) {
    if (!appendStr(out, indent, maxBytes) ||
        !appendStr(out, "<sound name=\"", maxBytes) ||
        !appendEscaped(out, patch.name, maxBytes) ||
        !appendStr(out, "\">\n", maxBytes)) {
        return false;
    }
    if (!patch.osc1Type.empty()) {
        if (!appendStr(out, indent, maxBytes) ||
            !appendStr(out, "  <osc1 type=\"", maxBytes) ||
            !appendEscaped(out, patch.osc1Type, maxBytes) ||
            !appendStr(out, "\" />\n", maxBytes)) {
            return false;
        }
    }
    if (!appendStr(out, indent, maxBytes) ||
        !appendStr(out, "  <defaultParams env1Attack=\"", maxBytes) ||
        !appendStr(out, std::to_string(patch.attack), maxBytes) ||
        !appendStr(out, "\" env1Decay=\"", maxBytes) ||
        !appendStr(out, std::to_string(patch.decay), maxBytes) ||
        !appendStr(out, "\" env1Sustain=\"", maxBytes) ||
        !appendStr(out, std::to_string(patch.sustain), maxBytes) ||
        !appendStr(out, "\" env1Release=\"", maxBytes) ||
        !appendStr(out, std::to_string(patch.release), maxBytes) ||
        !appendStr(out, "\" />\n", maxBytes)) {
        return false;
    }
    if (!appendStr(out, indent, maxBytes) || !appendStr(out, "</sound>\n", maxBytes)) {
        return false;
    }
    return true;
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

std::expected<std::string, ExportError> exportOfficialSongXml(
    const core::Project& project,
    std::span<const ImportedPatchSummary> trackPatches,
    const std::optional<core::Arrangement>& arrangement,
    std::string_view firmwareVersion,
    std::size_t maxOutputBytes) {
    if (trackPatches.size() != project.tracks().size()) {
        return std::unexpected(ExportError::PatchCountMismatch);
    }

    std::set<std::string_view> seenNames;
    for (const auto& patch : trackPatches) {
        if (patch.name.empty()) return std::unexpected(ExportError::InvalidPatchName);
        if (!seenNames.insert(patch.name).second) {
            return std::unexpected(ExportError::DuplicatePatchName);
        }
    }

    if (arrangement.has_value()) {
        for (const auto& reg : arrangement->regions()) {
            bool valid = false;
            for (const auto& tr : project.tracks()) {
                if (tr.id() == reg.trackId) {
                    for (const auto& cd : tr.clips()) {
                        if (core::clipIdOf(cd) == reg.clipId) {
                            valid = true;
                            break;
                        }
                    }
                    break;
                }
            }
            if (!valid) return std::unexpected(ExportError::InvalidArrangement);
        }
    }

    std::string out;
    if (!appendStr(out, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<song firmwareVersion=\"", maxOutputBytes) ||
        !appendEscaped(out, firmwareVersion, maxOutputBytes) ||
        !appendStr(out, "\">\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }

    // <instruments>
    if (!appendStr(out, "  <instruments>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    for (std::size_t i = 0; i < project.tracks().size(); ++i) {
        const auto& tr = project.tracks()[i];
        const auto& patch = trackPatches[i];
        if (tr.kind() == core::TrackKind::Synth) {
            if (!appendSoundBody(out, patch, "    ", maxOutputBytes)) {
                return std::unexpected(ExportError::ByteLimit);
            }
        } else {
            if (!appendStr(out, "    <kit name=\"", maxOutputBytes) ||
                !appendEscaped(out, patch.name, maxOutputBytes) ||
                !appendStr(out, "\" />\n", maxOutputBytes)) {
                return std::unexpected(ExportError::ByteLimit);
            }
        }
    }
    if (!appendStr(out, "  </instruments>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }

    // <sections>
    if (!appendStr(out, "  <sections>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    for (const auto& sec : project.sections()) {
        const int repeatsAttr = (sec.maxRepeats() == 0u) ? -1 : static_cast<int>(sec.maxRepeats());
        if (!appendStr(out, "    <section id=\"", maxOutputBytes) ||
            !appendStr(out, std::to_string(sec.id().value()), maxOutputBytes) ||
            !appendStr(out, "\" numRepeats=\"", maxOutputBytes) ||
            !appendStr(out, std::to_string(repeatsAttr), maxOutputBytes) ||
            !appendStr(out, "\" />\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
    }
    if (!appendStr(out, "  </sections>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }

    // Collect all clips ordered by ClipId ascending so re-import preserves ClipId mapping.
    struct ClipExportRef final {
        std::size_t trackIndex;
        const core::ClipDefinition* clipDef;
        core::ClipId clipId;
        std::uint8_t sectionId;
    };
    std::vector<ClipExportRef> allClips;
    for (std::size_t ti = 0; ti < project.tracks().size(); ++ti) {
        for (const auto& cd : project.tracks()[ti].clips()) {
            const auto cid = core::clipIdOf(cd);
            std::uint8_t secId = 0;
            for (const auto& sec : project.sections()) {
                for (const auto refCid : sec.clipIds()) {
                    if (refCid == cid) {
                        secId = sec.id().value();
                        break;
                    }
                }
            }
            allClips.push_back(ClipExportRef{ti, &cd, cid, secId});
        }
    }
    std::sort(allClips.begin(), allClips.end(), [](const ClipExportRef& a, const ClipExportRef& b) {
        return a.clipId.value() < b.clipId.value();
    });

    // <sessionClips>
    if (!appendStr(out, "  <sessionClips>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
    for (const auto& ref : allClips) {
        const auto& patch = trackPatches[ref.trackIndex];
        const auto loopLen = core::clipLoopLengthOf(*ref.clipDef);
        if (!appendStr(out, "    <instrumentClip instrumentPresetName=\"", maxOutputBytes) ||
            !appendEscaped(out, patch.name, maxOutputBytes) ||
            !appendStr(out, "\" length=\"", maxOutputBytes) ||
            !appendStr(out, std::to_string(loopLen.value()), maxOutputBytes) ||
            !appendStr(out, "\" section=\"", maxOutputBytes) ||
            !appendStr(out, std::to_string(ref.sectionId), maxOutputBytes) ||
            !appendStr(out, "\">\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
        if (patch.hasClipOverride) {
            if (!appendStr(out, "      <params />\n", maxOutputBytes)) {
                return std::unexpected(ExportError::ByteLimit);
            }
        }
        if (!appendStr(out, "      <noteRows>\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
        if (const auto* synth = std::get_if<core::SynthClip>(ref.clipDef)) {
            std::map<std::int32_t, std::vector<core::Note>> byPitch;
            for (const auto& note : synth->clip.notes()) {
                byPitch[note.pitch().value()].push_back(note);
            }
            for (const auto& [yVal, rowNotes] : byPitch) {
                if (!appendStr(out, "        <noteRow y=\"", maxOutputBytes) ||
                    !appendStr(out, std::to_string(yVal), maxOutputBytes) ||
                    !appendStr(out, "\" noteDataWithLift=\"", maxOutputBytes) ||
                    !appendNoteDataWithLift(out, rowNotes, synth->clip.loopLength(), maxOutputBytes) ||
                    !appendStr(out, "\" />\n", maxOutputBytes)) {
                    return std::unexpected(ExportError::ByteLimit);
                }
            }
        } else {
            const auto& kit = std::get<core::KitClip>(*ref.clipDef);
            for (const auto& row : kit.rows()) {
                if (!appendStr(out, "        <noteRow y=\"", maxOutputBytes) ||
                    !appendStr(out, std::to_string(row.triggerPitch().value()), maxOutputBytes) ||
                    !appendStr(out, "\" length=\"", maxOutputBytes) ||
                    !appendStr(out, std::to_string(row.loopLength().value()), maxOutputBytes) ||
                    !appendStr(out, "\" noteDataWithLift=\"", maxOutputBytes) ||
                    !appendNoteDataWithLift(out, row.notes(), row.loopLength(), maxOutputBytes) ||
                    !appendStr(out, "\" />\n", maxOutputBytes)) {
                    return std::unexpected(ExportError::ByteLimit);
                }
            }
        }
        if (!appendStr(out, "      </noteRows>\n    </instrumentClip>\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
    }
    if (!appendStr(out, "  </sessionClips>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }

    // Optional <arrangement>
    if (arrangement.has_value()) {
        if (!appendStr(out, "  <arrangement>\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
        for (const auto& reg : arrangement->regions()) {
            if (!appendStr(out, "    <region id=\"", maxOutputBytes) ||
                !appendStr(out, std::to_string(reg.id.value()), maxOutputBytes) ||
                !appendStr(out, "\" trackId=\"", maxOutputBytes) ||
                !appendStr(out, std::to_string(reg.trackId.value()), maxOutputBytes) ||
                !appendStr(out, "\" clipId=\"", maxOutputBytes) ||
                !appendStr(out, std::to_string(reg.clipId.value()), maxOutputBytes) ||
                !appendStr(out, "\" start=\"", maxOutputBytes) ||
                !appendStr(out, std::to_string(reg.start.value()), maxOutputBytes) ||
                !appendStr(out, "\" length=\"", maxOutputBytes) ||
                !appendStr(out, std::to_string(reg.length.value()), maxOutputBytes) ||
                !appendStr(out, "\" />\n", maxOutputBytes)) {
                return std::unexpected(ExportError::ByteLimit);
            }
        }
        if (!appendStr(out, "  </arrangement>\n", maxOutputBytes)) {
            return std::unexpected(ExportError::ByteLimit);
        }
    }

    if (!appendStr(out, "</song>\n", maxOutputBytes)) {
        return std::unexpected(ExportError::ByteLimit);
    }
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
