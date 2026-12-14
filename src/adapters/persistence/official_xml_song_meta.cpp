// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_song_meta.hpp"
#include "official_xml_patch_parser.hpp"
#include <algorithm>
#include <vector>

namespace deluge::adapters::persistence::detail {
namespace {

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
                    const auto pos = parseInt<std::uint64_t>(ci.prop("pos").value_or(""));
                    const auto len = parseInt<std::uint32_t>(ci.prop("length").value_or(""));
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

void parseSongFxMeta(const XmlNode& root, ImportedSongMeta& meta) noexcept {
    if (auto mf = root.prop("modFXType")) meta.modFxType = std::string(*mf);
    if (const auto* rv = root.firstChild("reverb")) {
        if (auto v = rv->prop("roomSize")) meta.reverbRoomSize = parseOfficialParamInt32(*v);
        if (auto v = rv->prop("dampening")) meta.reverbDampening = parseOfficialParamInt32(*v);
        else if (auto v2 = rv->prop("damp")) meta.reverbDampening = parseOfficialParamInt32(*v2);
        if (auto v = rv->prop("width")) meta.reverbWidth = parseOfficialParamInt32(*v);
        if (auto v = rv->prop("pan")) meta.reverbPan = parseOfficialParamInt32(*v);
    }
    if (const auto* dl = root.firstChild("delay")) {
        if (auto v = dl->prop("pingPong")) meta.delayPingPong = (*v == "1" || *v == "true");
        if (auto v = dl->prop("analog")) meta.delayAnalog = (*v == "1" || *v == "true");
        if (auto v = dl->prop("syncLevel")) {
            meta.delaySyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*v).value_or(7), 0, 12));
        }
    }
    if (const auto* sp = root.firstChild("songParams")) {
        if (auto v = sp->prop("volume")) meta.masterVolume = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("pan")) meta.masterPan = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("reverbAmount")) meta.masterReverbAmount = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("modFXRate")) meta.masterModFxRate = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("modFXDepth")) meta.masterModFxDepth = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("bitCrush")) meta.masterBitcrushAmount = parseOfficialParamInt32(*v);
        if (auto v = sp->prop("sampleRateReduction")) meta.masterSampleRateReduction = parseOfficialParamInt32(*v);
        if (const auto* sd = sp->firstChild("delay")) {
            if (auto v = sd->prop("rate")) meta.masterDelayRate = parseOfficialParamInt32(*v);
            if (auto v = sd->prop("feedback")) meta.masterDelayFeedback = parseOfficialParamInt32(*v);
        }
        if (const auto* sl = sp->firstChild("lpf")) {
            if (auto v = sl->prop("frequency")) meta.masterLpfFrequency = parseOfficialParamInt32(*v);
            if (auto v = sl->prop("resonance")) meta.masterLpfResonance = parseOfficialParamInt32(*v);
        }
        if (const auto* sh = sp->firstChild("hpf")) {
            if (auto v = sh->prop("frequency")) meta.masterHpfFrequency = parseOfficialParamInt32(*v);
            if (auto v = sh->prop("resonance")) meta.masterHpfResonance = parseOfficialParamInt32(*v);
        }
        if (const auto* eq = sp->firstChild("equalizer")) {
            if (auto v = eq->prop("bass")) meta.masterBass = parseOfficialParamInt32(*v);
            if (auto v = eq->prop("treble")) meta.masterTreble = parseOfficialParamInt32(*v);
        }
    }
}

} // namespace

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
    if (auto sw = root.prop("swingAmount")) {
        meta.swingAmount = static_cast<std::int8_t>(std::clamp(parseInt<int>(*sw).value_or(0), -49, 49));
    }
    if (auto si = root.prop("swingInterval")) {
        meta.swingInterval = static_cast<std::uint32_t>(std::clamp(parseInt<int>(*si).value_or(6), 1, 96));
    }
    if (auto rn = root.prop("rootNote")) {
        meta.rootNote = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*rn).value_or(0), 0, 11));
    } else if (auto key = root.prop("key")) {
        meta.rootNote = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*key).value_or(0), 0, 11));
    }
    if (auto ik = root.prop("inKeyMode")) meta.inKeyMode = (*ik == "1" || *ik == "true");
    if (auto sc = root.prop("scale")) {
        meta.scaleName = std::string(*sc);
        meta.scaleMask = scaleMaskForName(*sc);
    }
    if (auto xs = root.prop("xScroll")) meta.xScroll = parseInt<std::int32_t>(*xs).value_or(0);
    if (auto xz = root.prop("xZoom")) meta.xZoom = static_cast<std::uint32_t>(std::max(1, parseInt<int>(*xz).value_or(1)));
    const auto magStr = root.prop("inputTickMagnitude").value_or(root.prop("insideWorldTickMagnitude").value_or(""));
    if (!magStr.empty()) {
        if (auto mag = parseInt<int>(magStr)) {
            const int cm = std::clamp(*mag, -3, 5);
            const std::uint32_t tpq = (cm >= 0) ? (24u << cm) : (24u >> (-cm));
            meta.ticksPerQuarter = static_cast<std::uint16_t>(std::clamp<std::uint32_t>(tpq, 1u, 960u));
        }
    }
    if (const auto* modeNotes = root.firstChild("modeNotes")) {
        std::uint16_t mask = 0u;
        for (const auto& ch : modeNotes->children) {
            const auto valStr = ch.attr("value").value_or(ch.text);
            if (!valStr.empty()) {
                if (auto deg = parseInt<int>(valStr); deg && *deg >= 0 && *deg < 12) {
                    mask |= static_cast<std::uint16_t>(1u << *deg);
                }
            }
        }
        if (mask != 0u) meta.scaleMask = mask;
    }
    parseSongFxMeta(root, meta);
    return meta;
}

std::uint16_t parseSongBpm(const XmlNode& root) noexcept {
    if (auto tpttAttr = root.prop("timePerTimerTick")) {
        if (auto tpttInt = parseInt<std::uint64_t>(*tpttAttr); tpttInt && *tpttInt > 0u) {
            double tptt = static_cast<double>(*tpttInt);
            if (auto fracAttr = root.prop("timerTickFraction")) {
                if (auto frac = parseInt<std::uint64_t>(*fracAttr)) {
                    tptt += static_cast<double>(*frac) / 4294967296.0;
                }
            }
            // Official Deluge Song::setBPM: timePerTimerTick = 110250 / (bpm * 2^inputTickMagnitude)
            double bpm = 110250.0 / tptt;
            const auto magStr = root.prop("inputTickMagnitude").value_or(root.prop("insideWorldTickMagnitude").value_or(""));
            if (!magStr.empty()) {
                if (auto mag = parseInt<int>(magStr)) {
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

} // namespace deluge::adapters::persistence::detail

namespace deluge::adapters::persistence {
namespace {
constexpr std::size_t kMaxPresetInputBytes = 4u * 1024u * 1024u;
} // namespace

std::expected<ImportedSynthPreset, ImportError> importOfficialSynthPresetXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxPresetInputBytes) return std::unexpected(ImportError::InputTooLarge);
    auto root = detail::parseXmlDocument(xmlBytes);
    if (!root) return std::unexpected(root.error());
    if (root->name != "sound") return std::unexpected(ImportError::UnexpectedRootElement);

    std::vector<ImportDiagnostic> diagnostics;
    std::string firmwareVersion;
    if (auto fw = root->attr("firmwareVersion")) {
        firmwareVersion = std::string(*fw);
        detail::checkFirmwareVersion(firmwareVersion, diagnostics);
    }
    detail::scanCommunityAttributesAndChildren(*root, diagnostics);
    if (root->firstChild("noteRows") || root->firstChild("sessionClips")) {
        diagnostics.push_back({
            DiagnosticSeverity::Warning,
            DiagnosticCode::IgnoredPresetNoteData,
            "noteRows",
            "Synth presets exclude note patterns (CORE-002); embedded note data ignored"});
    }
    return ImportedSynthPreset{std::move(firmwareVersion), detail::parseSoundPatchSummary(*root), std::move(diagnostics)};
}

std::expected<ImportedKitPreset, ImportError> importOfficialKitPresetXml(std::string_view xmlBytes) {
    if (xmlBytes.size() > kMaxPresetInputBytes) return std::unexpected(ImportError::InputTooLarge);
    auto root = detail::parseXmlDocument(xmlBytes);
    if (!root) return std::unexpected(root.error());
    if (root->name != "kit") return std::unexpected(ImportError::UnexpectedRootElement);

    std::vector<ImportDiagnostic> diagnostics;
    std::string firmwareVersion;
    if (auto fw = root->attr("firmwareVersion")) {
        firmwareVersion = std::string(*fw);
        detail::checkFirmwareVersion(firmwareVersion, diagnostics);
    }
    detail::scanCommunityAttributesAndChildren(*root, diagnostics);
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
                detail::scanCommunityAttributesAndChildren(child, diagnostics);
                drums.push_back(detail::parseSoundPatchSummary(child));
            }
        }
    }
    return ImportedKitPreset{std::move(firmwareVersion), std::move(drums), std::move(diagnostics)};
}

} // namespace deluge::adapters::persistence
