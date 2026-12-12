// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_patch_parser.hpp"
#include <algorithm>
#include <cctype>
#include <utility>

namespace deluge::adapters::persistence::detail {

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
    if (auto v = params.attr("modulator1Amount")) patch.modulator1Amount = parseOfficialParamInt32(*v);
    if (auto v = params.attr("modulator2Amount")) patch.modulator2Amount = parseOfficialParamInt32(*v);
    if (auto v = params.attr("carrier1Feedback")) patch.carrier1Feedback = parseOfficialParamInt32(*v);
    if (auto v = params.attr("carrier2Feedback")) patch.carrier2Feedback = parseOfficialParamInt32(*v);
}

void parseSoundSubNodes(const XmlNode& soundNode, ImportedPatchSummary& patch) {
    if (const auto* l1 = soundNode.firstChild("lfo1")) {
        if (auto t = l1->attr("type")) patch.lfo1Type = std::string(*t);
        if (auto s = l1->attr("syncLevel")) patch.lfo1SyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 12));
    }
    if (const auto* l2 = soundNode.firstChild("lfo2")) {
        if (auto t = l2->attr("type")) patch.lfo2Type = std::string(*t);
        if (auto s = l2->attr("syncLevel")) patch.lfo2SyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 12));
    }
    if (const auto* dl = soundNode.firstChild("delay")) {
        if (auto p = dl->attr("pingPong")) patch.delayPingPong = (*p == "1" || *p == "true");
        if (auto a = dl->attr("analog")) patch.delayAnalog = (*a == "1" || *a == "true");
        if (auto s = dl->attr("syncLevel")) patch.delaySyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 12));
    }
    if (const auto* rv = soundNode.firstChild("reverb")) {
        if (auto r = rv->attr("roomSize")) patch.reverbRoomSize = parseOfficialParamInt32(*r);
        if (auto d = rv->attr("damp")) patch.reverbDamping = parseOfficialParamInt32(*d);
        if (auto w = rv->attr("width")) patch.reverbWidth = parseOfficialParamInt32(*w);
    }
    if (const auto* sc = soundNode.firstChild("sidechain")) {
        if (auto s = sc->attr("syncLevel")) patch.sidechainSyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 12));
    } else if (const auto* cp = soundNode.firstChild("compressor")) {
        if (auto s = cp->attr("syncLevel")) patch.sidechainSyncLevel = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*s).value_or(0), 0, 12));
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
    if (const auto* knobs = soundNode.firstChild("modKnobs")) {
        for (const auto& k : knobs->children) {
            if (k.name != "modKnob") continue;
            ImportedModKnob mk{};
            if (auto cp = k.attr("controlsParam")) mk.controlsParam = std::string(*cp);
            if (auto ps = k.attr("patchAmountFromSource")) mk.patchAmountFromSource = std::string(*ps);
            if (!mk.controlsParam.empty()) patch.modKnobs.push_back(std::move(mk));
        }
    }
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
    if (auto vp = soundNode.attr("voicePriority")) patch.voicePriority = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*vp).value_or(1), 0, 2));
    if (auto cl = soundNode.attr("clippingAmount")) patch.clippingAmount = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*cl).value_or(0), 0, 15));
    if (auto cg = soundNode.attr("chokeGroup")) patch.chokeGroup = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*cg).value_or(0), 0, 15));

    if (const auto* osc1 = soundNode.firstChild("osc1")) {
        if (auto type = osc1->attr("type")) patch.osc1Type = std::string(*type);
        if (auto fileName = osc1->attr("fileName")) patch.samplePath = std::string(*fileName);
        if (auto tr = osc1->attr("transpose")) patch.osc1Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc1->attr("cents")) patch.osc1Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto lm = osc1->attr("loopMode")) patch.sampleLoopMode = std::string(*lm);
        if (auto rv = osc1->attr("reversed")) patch.sampleReversed = (*rv == "1" || *rv == "true");
        if (auto ts = osc1->attr("timeStretchEnable")) patch.timeStretchEnable = (*ts == "1" || *ts == "true");
        if (auto ta = osc1->attr("timeStretchAmount")) patch.timeStretchAmount = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ta).value_or(0), -48, 48));
        if (const auto* ranges = osc1->firstChild("sampleRanges")) parseSampleRangesNode(*ranges, patch);
    }
    if (const auto* osc2 = soundNode.firstChild("osc2")) {
        if (auto type = osc2->attr("type")) patch.osc2Type = std::string(*type);
        if (auto tr = osc2->attr("transpose")) patch.osc2Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc2->attr("cents")) patch.osc2Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto sy = osc2->attr("oscillatorSync")) patch.osc2Sync = (*sy == "1" || *sy == "true");
    }
    parseSoundSubNodes(soundNode, patch);
    if (const auto* params = soundNode.firstChild("defaultParams")) parseDefaultParamsNode(*params, patch);
    return patch;
}

ImportedPatchSummary parseKitPatchSummary(const XmlNode& kitNode) {
    ImportedPatchSummary patch;
    if (auto name = kitNode.attr("name")) patch.name = std::string(*name);
    if (const auto* sel = kitNode.firstChild("selectedDrumIndex")) {
        if (auto idx = sel->attr("value")) {
            patch.selectedDrumIndex = static_cast<std::uint16_t>(std::max(0, parseInt<int>(*idx).value_or(0)));
        }
    }
    if (const auto* sources = kitNode.firstChild("soundSources")) {
        for (const auto& snd : sources->children) {
            if (snd.name == "sound" || snd.name == "drum") {
                auto sp = parseSoundPatchSummary(snd);
                if (const auto* samp = snd.firstChild("sample"); samp && sp.samplePath.empty()) {
                    if (auto fn = samp->attr("fileName")) sp.samplePath = std::string(*fn);
                }
                patch.drumSamplePaths.push_back(std::move(sp.samplePath));
                patch.drumChokeGroups.push_back(sp.chokeGroup);
            } else if (snd.name == "sample") {
                patch.drumSamplePaths.push_back(std::string(snd.attr("fileName").value_or("")));
                patch.drumChokeGroups.push_back(0u);
            } else if (snd.name == "midi") {
                const auto ch = static_cast<std::uint8_t>(
                    std::clamp(parseInt<int>(snd.attr("channel").value_or("1")).value_or(1), 1, 16));
                patch.drumMidiChannels.push_back(ch);
            } else if (snd.name == "gate") {
                const auto ch = static_cast<std::uint8_t>(
                    std::clamp(parseInt<int>(snd.attr("channel").value_or("1")).value_or(1), 1, 4));
                patch.drumGateChannels.push_back(ch);
            }
        }
    }
    parseSoundSubNodes(kitNode, patch);
    return patch;
}

void parseClipExtensions(
    const XmlNode& clipNode,
    ImportedPatchSummary& patch,
    std::vector<ImportDiagnostic>& diagnostics) {
    if (auto ik = clipNode.attr("inKeyMode")) patch.clipInKeyMode = (*ik == "1" || *ik == "true");
    if (auto ys = clipNode.attr("yScroll")) patch.clipYScroll = parseInt<std::int32_t>(*ys).value_or(0);
    if (auto ip = clipNode.attr("isPlaying")) patch.clipIsPlaying = (*ip == "1" || *ip == "true");
    if (auto is = clipNode.attr("isSoloing")) patch.clipIsSoloing = (*is == "1" || *is == "true");
    if (auto co = clipNode.attr("colourOffset")) {
        patch.clipColourOffset = static_cast<std::int8_t>(std::clamp(parseInt<int>(*co).value_or(0), -120, 120));
    }
    if (auto ae = clipNode.attr("affectEntire")) patch.clipAffectEntire = (*ae == "1" || *ae == "true");
    if (const auto* sel = clipNode.firstChild("selectedDrumIndex")) {
        if (auto v = sel->attr("value")) {
            patch.selectedDrumIndex = static_cast<std::uint16_t>(std::max(0, parseInt<int>(*v).value_or(0)));
        }
    }
    if (const auto* autoNode = clipNode.firstChild("automation")) {
        (void)autoNode;
        patch.hasAutomation = true;
    }
    if (const auto* knobs = clipNode.firstChild("modKnobs")) {
        for (const auto& k : knobs->children) {
            if (k.name != "modKnob") continue;
            ImportedModKnob mk{};
            if (auto cp = k.attr("controlsParam")) mk.controlsParam = std::string(*cp);
            if (auto ps = k.attr("patchAmountFromSource")) mk.patchAmountFromSource = std::string(*ps);
            if (!mk.controlsParam.empty()) patch.modKnobs.push_back(std::move(mk));
        }
    }
    if (const auto* params = clipNode.firstChild("params")) {
        for (const auto& p : params->children) {
            if (p.name == "param") {
                ImportedParamOverride po{};
                if (auto nm = p.attr("name")) po.name = std::string(*nm);
                if (auto vl = p.attr("value")) po.value = parseOfficialParamInt32(*vl).value_or(0);
                po.hasAutomation = (p.firstChild("automation") != nullptr);
                if (po.hasAutomation) patch.hasAutomation = true;
                patch.clipParamOverrides.push_back(std::move(po));
            } else if (p.name == "automation") {
                patch.hasAutomation = true;
            }
        }
    }
    if (clipNode.firstChild("params") || clipNode.firstChild("modKnobs")) {
        patch.hasClipOverride = true;
        diagnostics.push_back({
            DiagnosticSeverity::Info,
            DiagnosticCode::ClipPatchOverridePresent,
            "instrumentClip.params",
            "Clip-level parameter override detected; preserved as clip-level override without mutating Track base patch"});
    }
}

std::uint16_t scaleMaskForName(std::string_view name) noexcept {
    if (name == "major" || name == "MAJOR") return 0x0AB5u;
    if (name == "minor" || name == "MINOR") return 0x05ADu;
    if (name == "dorian" || name == "DORIAN") return 0x06ADu;
    if (name == "phrygian" || name == "PHRYGIAN") return 0x05ABu;
    if (name == "lydian" || name == "LYDIAN") return 0x0AD5u;
    if (name == "mixolydian" || name == "MIXOLYDIAN") return 0x06B5u;
    if (name == "locrian" || name == "LOCRIAN") return 0x056Bu;
    if (name == "pentatonicMinor" || name == "PENTATONIC_MINOR") return 0x04A9u;
    if (name == "chromatic" || name == "CHROMATIC") return 0x0FFFu;
    return 0x0AB5u;
}

} // namespace deluge::adapters::persistence::detail
