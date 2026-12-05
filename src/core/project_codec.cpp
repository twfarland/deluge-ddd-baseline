// SPDX-License-Identifier: GPL-3.0-or-later
#include "project_codec.hpp"
#include <cstdint>

namespace deluge::core {
namespace {

constexpr std::uint8_t kMagic[4] = {'D', 'P', 'R', 'J'};
constexpr std::uint8_t kVersion = 1;

bool pushU8(std::vector<std::byte>& out, std::uint8_t v, std::size_t maxBytes) {
    if (out.size() + 1 > maxBytes) return false;
    out.push_back(static_cast<std::byte>(v));
    return true;
}

bool pushU16(std::vector<std::byte>& out, std::uint16_t v, std::size_t maxBytes) {
    if (out.size() + 2 > maxBytes) return false;
    out.push_back(static_cast<std::byte>(v & 0xFFU));
    out.push_back(static_cast<std::byte>((v >> 8) & 0xFFU));
    return true;
}

bool pushU32(std::vector<std::byte>& out, std::uint32_t v, std::size_t maxBytes) {
    if (out.size() + 4 > maxBytes) return false;
    for (unsigned i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::byte>((v >> (i * 8U)) & 0xFFU));
    }
    return true;
}

bool pushI32(std::vector<std::byte>& out, std::int32_t v, std::size_t maxBytes) {
    return pushU32(out, static_cast<std::uint32_t>(v), maxBytes);
}

bool pushBytes(std::vector<std::byte>& out, std::span<const std::byte> src, std::size_t maxBytes) {
    if (src.size() > maxBytes || out.size() > maxBytes - src.size()) return false;
    out.insert(out.end(), src.begin(), src.end());
    return true;
}

struct Reader final {
    std::span<const std::byte> data;
    std::size_t pos{0};

    std::expected<std::uint8_t, ProjectCodecError> u8() {
        if (pos + 1 > data.size()) return std::unexpected(ProjectCodecError::Truncated);
        return static_cast<std::uint8_t>(data[pos++]);
    }

    std::expected<std::uint16_t, ProjectCodecError> u16() {
        if (pos + 2 > data.size()) return std::unexpected(ProjectCodecError::Truncated);
        const std::uint16_t v =
            static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[pos])) |
            static_cast<std::uint16_t>(
                static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[pos + 1])) << 8U);
        pos += 2;
        return v;
    }

    std::expected<std::uint32_t, ProjectCodecError> u32() {
        if (pos + 4 > data.size()) return std::unexpected(ProjectCodecError::Truncated);
        std::uint32_t v = 0;
        for (unsigned i = 0; i < 4; ++i) {
            v |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[pos + i])) << (i * 8U);
        }
        pos += 4;
        return v;
    }

    std::expected<std::int32_t, ProjectCodecError> i32() {
        auto u = u32();
        if (!u) return std::unexpected(u.error());
        return static_cast<std::int32_t>(*u);
    }

    std::expected<std::span<const std::byte>, ProjectCodecError> slice(std::size_t len) {
        if (len > data.size() - pos) return std::unexpected(ProjectCodecError::Truncated);
        auto s = data.subspan(pos, len);
        pos += len;
        return s;
    }
};

} // namespace

std::expected<std::vector<std::byte>, ProjectCodecError> encodeProject(
    const Project& project, ProjectCodecLimits limits) {
    if (project.tracks().size() > limits.tracks) {
        return std::unexpected(ProjectCodecError::TrackLimit);
    }
    if (project.sections().size() > limits.sections) {
        return std::unexpected(ProjectCodecError::SectionLimit);
    }

    std::size_t totalClips = 0;
    std::size_t totalRows = 0;
    std::size_t totalNotes = 0;
    for (const auto& track : project.tracks()) {
        if (track.clips().size() > limits.clips - totalClips) {
            return std::unexpected(ProjectCodecError::ClipLimit);
        }
        totalClips += track.clips().size();
        for (const auto& clipDef : track.clips()) {
            if (const auto* synth = std::get_if<SynthClip>(&clipDef)) {
                if (synth->clip.notes().size() > limits.notes - totalNotes) {
                    return std::unexpected(ProjectCodecError::NoteLimit);
                }
                totalNotes += synth->clip.notes().size();
            } else {
                const auto& kit = std::get<KitClip>(clipDef);
                if (kit.rows().size() > limits.rows - totalRows) {
                    return std::unexpected(ProjectCodecError::RowLimit);
                }
                totalRows += kit.rows().size();
                for (const auto& row : kit.rows()) {
                    if (row.notes().size() > limits.notes - totalNotes) {
                        return std::unexpected(ProjectCodecError::NoteLimit);
                    }
                    totalNotes += row.notes().size();
                }
            }
        }
    }

    std::vector<std::byte> out;
    for (std::uint8_t m : kMagic) {
        if (!pushU8(out, m, limits.bytes)) return std::unexpected(ProjectCodecError::ByteLimit);
    }
    if (!pushU8(out, kVersion, limits.bytes) ||
        !pushU8(out, 0U, limits.bytes) ||
        !pushU32(out, static_cast<std::uint32_t>(project.tracks().size()), limits.bytes) ||
        !pushU32(out, static_cast<std::uint32_t>(project.sections().size()), limits.bytes)) {
        return std::unexpected(ProjectCodecError::ByteLimit);
    }

    for (const auto& track : project.tracks()) {
        const std::uint8_t kindByte = (track.kind() == TrackKind::Synth) ? 0U : 1U;
        if (!pushU32(out, track.id().value(), limits.bytes) ||
            !pushU8(out, kindByte, limits.bytes) ||
            !pushU32(out, static_cast<std::uint32_t>(track.clips().size()), limits.bytes)) {
            return std::unexpected(ProjectCodecError::ByteLimit);
        }
        for (const auto& clipDef : track.clips()) {
            if (const auto* synth = std::get_if<SynthClip>(&clipDef)) {
                auto payload = encodeClip(synth->clip, CodecLimits{limits.bytes, limits.notes});
                if (!payload) {
                    return std::unexpected(payload.error().code == CodecErrorCode::ByteLimit
                                               ? ProjectCodecError::ByteLimit
                                               : ProjectCodecError::InvalidClipPayload);
                }
                if (!pushU8(out, 0U, limits.bytes) ||
                    !pushU32(out, static_cast<std::uint32_t>(payload->size()), limits.bytes) ||
                    !pushBytes(out, *payload, limits.bytes)) {
                    return std::unexpected(ProjectCodecError::ByteLimit);
                }
            } else {
                const auto& kit = std::get<KitClip>(clipDef);
                if (!pushU8(out, 1U, limits.bytes) ||
                    !pushU32(out, kit.id().value(), limits.bytes) ||
                    !pushU32(out, kit.loopLength().value(), limits.bytes) ||
                    !pushU32(out, static_cast<std::uint32_t>(kit.rows().size()), limits.bytes)) {
                    return std::unexpected(ProjectCodecError::ByteLimit);
                }
                for (const auto& row : kit.rows()) {
                    auto rowClip = Clip::create(kit.id(), row.loopLength(), row.notes());
                    if (!rowClip) return std::unexpected(ProjectCodecError::InvalidClipPayload);
                    auto payload = encodeClip(*rowClip, CodecLimits{limits.bytes, limits.notes});
                    if (!payload) {
                        return std::unexpected(payload.error().code == CodecErrorCode::ByteLimit
                                                   ? ProjectCodecError::ByteLimit
                                                   : ProjectCodecError::InvalidClipPayload);
                    }
                    if (!pushU32(out, row.id().value(), limits.bytes) ||
                        !pushI32(out, row.triggerPitch().value(), limits.bytes) ||
                        !pushU32(out, static_cast<std::uint32_t>(payload->size()), limits.bytes) ||
                        !pushBytes(out, *payload, limits.bytes)) {
                        return std::unexpected(ProjectCodecError::ByteLimit);
                    }
                }
            }
        }
    }

    for (const auto& sec : project.sections()) {
        if (!pushU8(out, sec.id().value(), limits.bytes) ||
            !pushU16(out, sec.maxRepeats(), limits.bytes) ||
            !pushU32(out, static_cast<std::uint32_t>(sec.clipIds().size()), limits.bytes)) {
            return std::unexpected(ProjectCodecError::ByteLimit);
        }
        for (const auto cid : sec.clipIds()) {
            if (!pushU32(out, cid.value(), limits.bytes)) {
                return std::unexpected(ProjectCodecError::ByteLimit);
            }
        }
    }

    return out;
}

std::expected<Project, ProjectCodecError> decodeProject(
    std::span<const std::byte> bytes, ProjectCodecLimits limits) {
    if (bytes.size() > limits.bytes) {
        return std::unexpected(ProjectCodecError::ByteLimit);
    }
    Reader r{bytes, 0};
    for (std::uint8_t expected : kMagic) {
        auto b = r.u8();
        if (!b) return std::unexpected(b.error());
        if (*b != expected) return std::unexpected(ProjectCodecError::BadMagic);
    }
    auto ver = r.u8();
    if (!ver) return std::unexpected(ver.error());
    if (*ver != kVersion) return std::unexpected(ProjectCodecError::UnsupportedVersion);
    auto reserved = r.u8();
    if (!reserved) return std::unexpected(reserved.error());
    if (*reserved != 0U) return std::unexpected(ProjectCodecError::InvalidTag);

    auto trackCount = r.u32();
    auto sectionCount = r.u32();
    if (!trackCount) return std::unexpected(trackCount.error());
    if (!sectionCount) return std::unexpected(sectionCount.error());
    if (*trackCount > limits.tracks) return std::unexpected(ProjectCodecError::TrackLimit);
    if (*sectionCount > limits.sections) return std::unexpected(ProjectCodecError::SectionLimit);

    std::size_t totalClips = 0;
    std::size_t totalRows = 0;
    std::size_t totalNotes = 0;

    std::vector<Track> tracks;
    tracks.reserve(*trackCount);
    for (std::uint32_t t = 0; t < *trackCount; ++t) {
        auto rawTrackId = r.u32();
        auto kindByte = r.u8();
        auto clipCount = r.u32();
        if (!rawTrackId) return std::unexpected(rawTrackId.error());
        if (!kindByte) return std::unexpected(kindByte.error());
        if (!clipCount) return std::unexpected(clipCount.error());
        if (*kindByte != 0U && *kindByte != 1U) {
            return std::unexpected(ProjectCodecError::InvalidTag);
        }
        if (*clipCount > limits.clips - totalClips) {
            return std::unexpected(ProjectCodecError::ClipLimit);
        }
        totalClips += *clipCount;

        auto trackId = TrackId::create(*rawTrackId);
        if (!trackId) return std::unexpected(ProjectCodecError::InvalidProject);
        const TrackKind kind = (*kindByte == 0U) ? TrackKind::Synth : TrackKind::Kit;

        std::vector<ClipDefinition> clips;
        clips.reserve(*clipCount);
        for (std::uint32_t c = 0; c < *clipCount; ++c) {
            auto clipTag = r.u8();
            if (!clipTag) return std::unexpected(clipTag.error());
            if (*clipTag == 0U) {
                auto payloadLen = r.u32();
                if (!payloadLen) return std::unexpected(payloadLen.error());
                auto payload = r.slice(*payloadLen);
                if (!payload) return std::unexpected(payload.error());
                auto decoded = decodeClip(*payload, CodecLimits{limits.bytes, limits.notes - totalNotes});
                if (!decoded) {
                    return std::unexpected(decoded.error().code == CodecErrorCode::NoteLimit
                                               ? ProjectCodecError::NoteLimit
                                               : ProjectCodecError::InvalidClipPayload);
                }
                totalNotes += decoded->notes().size();
                clips.push_back(SynthClip{std::move(*decoded)});
            } else if (*clipTag == 1U) {
                auto rawClipId = r.u32();
                auto rawLoop = r.u32();
                auto rowCount = r.u32();
                if (!rawClipId) return std::unexpected(rawClipId.error());
                if (!rawLoop) return std::unexpected(rawLoop.error());
                if (!rowCount) return std::unexpected(rowCount.error());
                if (*rowCount > limits.rows - totalRows) {
                    return std::unexpected(ProjectCodecError::RowLimit);
                }
                totalRows += *rowCount;

                auto clipId = ClipId::create(*rawClipId);
                auto loopLen = TickDuration::create(*rawLoop);
                if (!clipId || !loopLen) return std::unexpected(ProjectCodecError::InvalidProject);

                std::vector<KitRow> rows;
                rows.reserve(*rowCount);
                for (std::uint32_t rw = 0; rw < *rowCount; ++rw) {
                    auto rawRowId = r.u32();
                    auto rawPitch = r.i32();
                    auto payloadLen = r.u32();
                    if (!rawRowId) return std::unexpected(rawRowId.error());
                    if (!rawPitch) return std::unexpected(rawPitch.error());
                    if (!payloadLen) return std::unexpected(payloadLen.error());
                    auto payload = r.slice(*payloadLen);
                    if (!payload) return std::unexpected(payload.error());

                    auto rowId = DrumRowId::create(*rawRowId);
                    auto pitch = Pitch::create(*rawPitch);
                    if (!rowId || !pitch) return std::unexpected(ProjectCodecError::InvalidProject);

                    auto decodedRow = decodeClip(*payload, CodecLimits{limits.bytes, limits.notes - totalNotes});
                    if (!decodedRow) {
                        return std::unexpected(decodedRow.error().code == CodecErrorCode::NoteLimit
                                                   ? ProjectCodecError::NoteLimit
                                                   : ProjectCodecError::InvalidClipPayload);
                    }
                    totalNotes += decodedRow->notes().size();
                    auto kitRow = KitRow::create(*rowId, *pitch, decodedRow->loopLength(), decodedRow->notes());
                    if (!kitRow) return std::unexpected(ProjectCodecError::InvalidProject);
                    rows.push_back(std::move(*kitRow));
                }
                auto kitClip = KitClip::create(*clipId, *loopLen, rows);
                if (!kitClip) return std::unexpected(ProjectCodecError::InvalidProject);
                clips.push_back(std::move(*kitClip));
            } else {
                return std::unexpected(ProjectCodecError::InvalidTag);
            }
        }
        auto track = Track::create(*trackId, kind, clips);
        if (!track) return std::unexpected(ProjectCodecError::InvalidProject);
        tracks.push_back(std::move(*track));
    }

    std::vector<Section> sections;
    sections.reserve(*sectionCount);
    for (std::uint32_t s = 0; s < *sectionCount; ++s) {
        auto rawSecId = r.u8();
        auto maxRep = r.u16();
        auto refCount = r.u32();
        if (!rawSecId) return std::unexpected(rawSecId.error());
        if (!maxRep) return std::unexpected(maxRep.error());
        if (!refCount) return std::unexpected(refCount.error());
        if (*refCount > limits.clips) return std::unexpected(ProjectCodecError::ClipLimit);
        auto secId = SectionId::create(*rawSecId);
        if (!secId) return std::unexpected(ProjectCodecError::InvalidProject);

        std::vector<ClipId> refs;
        refs.reserve(*refCount);
        for (std::uint32_t k = 0; k < *refCount; ++k) {
            auto rawCid = r.u32();
            if (!rawCid) return std::unexpected(rawCid.error());
            auto cid = ClipId::create(*rawCid);
            if (!cid) return std::unexpected(ProjectCodecError::InvalidProject);
            refs.push_back(*cid);
        }
        auto sec = Section::create(*secId, *maxRep, refs);
        if (!sec) return std::unexpected(ProjectCodecError::InvalidProject);
        sections.push_back(std::move(*sec));
    }

    if (r.pos != r.data.size()) {
        return std::unexpected(ProjectCodecError::TrailingBytes);
    }

    auto project = Project::create(tracks, sections);
    if (!project) return std::unexpected(ProjectCodecError::InvalidProject);
    return *project;
}

} // namespace deluge::core
