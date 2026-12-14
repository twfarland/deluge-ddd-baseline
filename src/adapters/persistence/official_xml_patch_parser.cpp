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

// Official 4.x XML encodes <defaultParams>/<soundParams> values as signed 32-bit hex (e.g. "0x80000000"),
// automated hex strings whose first 8 hex digits are the initial value (e.g. "0x4CCCCCA8E0000000..."),
// or signed decimal integers.
std::optional<std::int32_t> parseOfficialParamInt32(std::string_view sv) noexcept {
    if (sv.starts_with("0x") || sv.starts_with("0X")) {
        auto hex = sv.substr(2);
        if (hex.size() > 8u) hex = hex.substr(0, 8u);
        auto u = parseHexU32(hex);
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
    return name == "sessionLayout" || name == "gridLayout" ||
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

std::optional<std::int32_t> parseOfficialParamWithAutomation(
    std::string_view paramName,
    std::string_view sv,
    ImportedPatchSummary& patch) {
    auto base = parseOfficialParamInt32(sv);
    if (!base) return std::nullopt;
    if ((sv.starts_with("0x") || sv.starts_with("0X")) && sv.size() >= 26u) {
        const auto hex = sv.substr(2);
        const std::size_t tail = hex.size() - 8u;
        const std::size_t nodeCount = tail / 16u;
        if (nodeCount > 0u) {
            ImportedAutomationLane lane{std::string(paramName), {}};
            lane.nodes.reserve(nodeCount);
            for (std::size_t i = 0; i < nodeCount; ++i) {
                const auto rec = hex.substr(8u + i * 16u, 16u);
                const auto valU = parseHexU32(rec.substr(0, 8));
                const auto posU = parseHexU32(rec.substr(8, 8));
                if (!valU || !posU) break;
                const bool interp = ((*posU & 0x80000000u) != 0u);
                const std::uint32_t tick = (*posU & 0x7FFFFFFFu);
                lane.nodes.push_back({tick, static_cast<std::int32_t>(*valU), interp});
            }
            if (!lane.nodes.empty()) {
                patch.hasAutomation = true;
                auto it = std::find_if(patch.automationLanes.begin(), patch.automationLanes.end(),
                    [&](const ImportedAutomationLane& l) { return l.paramName == paramName; });
                if (it != patch.automationLanes.end()) *it = std::move(lane);
                else patch.automationLanes.push_back(std::move(lane));
            }
        }
    }
    return base;
}

void parseNestedParamBlocks(const XmlNode& params, ImportedPatchSummary& patch) {
    if (const auto* e1 = params.firstChild("envelope1")) {
        if (auto v = e1->prop("attack")) patch.attack = parseOfficialParamInt32(*v).value_or(patch.attack);
        if (auto v = e1->prop("decay")) patch.decay = parseOfficialParamInt32(*v).value_or(patch.decay);
        if (auto v = e1->prop("sustain")) patch.sustain = parseOfficialParamInt32(*v).value_or(patch.sustain);
        if (auto v = e1->prop("release")) patch.release = parseOfficialParamInt32(*v).value_or(patch.release);
    }
    if (const auto* e2 = params.firstChild("envelope2")) {
        if (auto v = e2->prop("attack")) patch.env2Attack = parseOfficialParamInt32(*v);
        if (auto v = e2->prop("decay")) patch.env2Decay = parseOfficialParamInt32(*v);
        if (auto v = e2->prop("sustain")) patch.env2Sustain = parseOfficialParamInt32(*v);
        if (auto v = e2->prop("release")) patch.env2Release = parseOfficialParamInt32(*v);
    }
    if (const auto* lpf = params.firstChild("lpf")) {
        if (auto v = lpf->prop("frequency")) patch.lpfFrequency = parseOfficialParamInt32(*v);
        if (auto v = lpf->prop("resonance")) patch.lpfResonance = parseOfficialParamInt32(*v);
    }
    if (const auto* hpf = params.firstChild("hpf")) {
        if (auto v = hpf->prop("frequency")) patch.hpfFrequency = parseOfficialParamInt32(*v);
        if (auto v = hpf->prop("resonance")) patch.hpfResonance = parseOfficialParamInt32(*v);
    }
    if (const auto* dl = params.firstChild("delay")) {
        if (auto v = dl->prop("rate")) patch.delayRate = parseOfficialParamInt32(*v);
        if (auto v = dl->prop("feedback")) patch.delayFeedback = parseOfficialParamInt32(*v);
    }
    if (const auto* eq = params.firstChild("equalizer")) {
        if (auto v = eq->prop("bass")) patch.bass = parseOfficialParamInt32(*v);
        if (auto v = eq->prop("treble")) patch.treble = parseOfficialParamInt32(*v);
    }
    if (const auto* cables = params.firstChild("patchCables")) {
        patch.patchCables.clear();
        for (const auto& c : cables->children) {
            if (c.name != "patchCable") continue;
            ImportedPatchCable pc{};
            if (auto s = c.prop("source")) pc.source = std::string(*s);
            if (auto d = c.prop("destination")) pc.destination = std::string(*d);
            if (auto a = c.prop("amount")) pc.amount = parseOfficialParamInt32(*a).value_or(0);
            if (!pc.source.empty() && !pc.destination.empty()) patch.patchCables.push_back(std::move(pc));
        }
    }
}

void parseDrumSoundParamsNode(const XmlNode& params, ImportedDrumPatch& drum) {
    if (const auto* e1 = params.firstChild("envelope1")) {
        if (auto v = e1->prop("attack")) drum.attack = parseOfficialParamInt32(*v).value_or(drum.attack);
        if (auto v = e1->prop("decay")) drum.decay = parseOfficialParamInt32(*v).value_or(drum.decay);
        if (auto v = e1->prop("sustain")) drum.sustain = parseOfficialParamInt32(*v).value_or(drum.sustain);
        if (auto v = e1->prop("release")) drum.release = parseOfficialParamInt32(*v).value_or(drum.release);
    }
    if (const auto* lpf = params.firstChild("lpf")) {
        if (auto v = lpf->prop("frequency")) drum.lpfFrequency = parseOfficialParamInt32(*v);
        if (auto v = lpf->prop("resonance")) drum.lpfResonance = parseOfficialParamInt32(*v);
    }
    if (const auto* hpf = params.firstChild("hpf")) {
        if (auto v = hpf->prop("frequency")) drum.hpfFrequency = parseOfficialParamInt32(*v);
    }
    if (auto v = params.prop("volume")) drum.volume = parseOfficialParamInt32(*v);
    if (auto v = params.prop("pan")) drum.pan = parseOfficialParamInt32(*v);
    if (auto v = params.prop("lpfFrequency")) drum.lpfFrequency = parseOfficialParamInt32(*v);
    if (auto v = params.prop("lpfResonance")) drum.lpfResonance = parseOfficialParamInt32(*v);
    if (auto v = params.prop("hpfFrequency")) drum.hpfFrequency = parseOfficialParamInt32(*v);
    if (auto v = params.prop("reverbAmount")) drum.reverbAmount = parseOfficialParamInt32(*v);
    if (auto v = params.prop("delayFeedback")) drum.delayFeedback = parseOfficialParamInt32(*v);
    if (auto v = params.prop("delayRate")) drum.delayRate = parseOfficialParamInt32(*v);
}

void parseDefaultParamsNode(const XmlNode& params, ImportedPatchSummary& patch) {
    parseNestedParamBlocks(params, patch);
    if (auto a = params.prop("env1Attack")) patch.attack = parseOfficialParamInt32(*a).value_or(0);
    if (auto d = params.prop("env1Decay")) patch.decay = parseOfficialParamInt32(*d).value_or(0);
    if (auto s = params.prop("env1Sustain")) patch.sustain = parseOfficialParamInt32(*s).value_or(0);
    if (auto r = params.prop("env1Release")) patch.release = parseOfficialParamInt32(*r).value_or(0);
    if (auto f = params.prop("lpfFrequency")) patch.lpfFrequency = parseOfficialParamWithAutomation("lpfFrequency", *f, patch);
    if (auto q = params.prop("lpfResonance")) patch.lpfResonance = parseOfficialParamWithAutomation("lpfResonance", *q, patch);
    if (auto f = params.prop("hpfFrequency")) patch.hpfFrequency = parseOfficialParamWithAutomation("hpfFrequency", *f, patch);
    if (auto q = params.prop("hpfResonance")) patch.hpfResonance = parseOfficialParamWithAutomation("hpfResonance", *q, patch);
    if (auto v = params.prop("volume")) patch.volume = parseOfficialParamWithAutomation("volume", *v, patch);
    if (auto p = params.prop("pan")) patch.pan = parseOfficialParamWithAutomation("pan", *p, patch);
    if (auto rv = params.prop("reverbAmount")) patch.reverbAmount = parseOfficialParamWithAutomation("reverbAmount", *rv, patch);
    if (auto dl = params.prop("delayFeedback")) patch.delayFeedback = parseOfficialParamWithAutomation("delayFeedback", *dl, patch);
    if (auto dr = params.prop("delayRate")) patch.delayRate = parseOfficialParamWithAutomation("delayRate", *dr, patch);
    if (auto v = params.prop("env2Attack")) patch.env2Attack = parseOfficialParamInt32(*v);
    if (auto v = params.prop("env2Decay")) patch.env2Decay = parseOfficialParamInt32(*v);
    if (auto v = params.prop("env2Sustain")) patch.env2Sustain = parseOfficialParamInt32(*v);
    if (auto v = params.prop("env2Release")) patch.env2Release = parseOfficialParamInt32(*v);
    if (auto v = params.prop("lfo1Rate")) patch.lfo1Rate = parseOfficialParamInt32(*v);
    if (auto v = params.prop("lfo2Rate")) patch.lfo2Rate = parseOfficialParamInt32(*v);
    if (auto v = params.prop("oscAVolume")) patch.oscAVolume = parseOfficialParamInt32(*v);
    if (auto v = params.prop("oscBVolume")) patch.oscBVolume = parseOfficialParamInt32(*v);
    if (auto v = params.prop("noiseVolume")) patch.noiseVolume = parseOfficialParamInt32(*v);
    if (auto v = params.prop("portamento")) patch.portamento = parseOfficialParamInt32(*v);
    if (auto v = params.prop("modFXRate")) patch.modFxRate = parseOfficialParamInt32(*v);
    if (auto v = params.prop("modFXDepth")) patch.modFxDepth = parseOfficialParamInt32(*v);
    if (auto v = params.prop("bitcrushAmount")) patch.bitcrushAmount = parseOfficialParamInt32(*v);
    if (auto v = params.prop("bitCrush")) patch.bitcrushAmount = parseOfficialParamInt32(*v);
    if (auto v = params.prop("sampleRateReduction")) patch.sampleRateReduction = parseOfficialParamInt32(*v);
    if (auto v = params.prop("bass")) patch.bass = parseOfficialParamInt32(*v);
    if (auto v = params.prop("treble")) patch.treble = parseOfficialParamInt32(*v);
    if (auto v = params.prop("compressorShape")) patch.compressorShape = parseOfficialParamInt32(*v);
    if (auto v = params.prop("sidechainSend")) patch.sidechainSend = parseOfficialParamInt32(*v);
    if (auto v = params.prop("sideChainSend")) patch.sidechainSend = parseOfficialParamInt32(*v);
    if (auto v = params.prop("arpeggiatorGate")) patch.arpeggiator.gate = parseOfficialParamInt32(*v);
    if (auto v = params.prop("arpeggiatorRate")) patch.arpeggiator.rate = parseOfficialParamInt32(*v);
    if (auto v = params.prop("modulator1Amount")) patch.modulator1Amount = parseOfficialParamWithAutomation("modulator1Amount", *v, patch);
    if (auto v = params.prop("modulator2Amount")) patch.modulator2Amount = parseOfficialParamWithAutomation("modulator2Amount", *v, patch);
    if (auto v = params.prop("modulator1Feedback")) patch.modulator1Feedback = parseOfficialParamWithAutomation("modulator1Feedback", *v, patch);
    if (auto v = params.prop("modulator2Feedback")) patch.modulator2Feedback = parseOfficialParamWithAutomation("modulator2Feedback", *v, patch);
    if (auto v = params.prop("carrier1Feedback")) patch.carrier1Feedback = parseOfficialParamWithAutomation("carrier1Feedback", *v, patch);
    if (auto v = params.prop("carrier2Feedback")) patch.carrier2Feedback = parseOfficialParamWithAutomation("carrier2Feedback", *v, patch);
    if (auto v = params.prop("oscAPulseWidth")) patch.oscAPulseWidth = parseOfficialParamInt32(*v);
    if (auto v = params.prop("oscBPulseWidth")) patch.oscBPulseWidth = parseOfficialParamInt32(*v);
    if (auto v = params.prop("modFXOffset")) patch.modFxOffset = parseOfficialParamInt32(*v);
    if (auto v = params.prop("modFXFeedback")) patch.modFxFeedback = parseOfficialParamInt32(*v);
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
        if (auto r = rv->prop("roomSize")) patch.reverbRoomSize = parseOfficialParamInt32(*r);
        if (auto d = rv->prop("dampening")) patch.reverbDamping = parseOfficialParamInt32(*d);
        else if (auto d2 = rv->prop("damp")) patch.reverbDamping = parseOfficialParamInt32(*d2);
        if (auto w = rv->prop("width")) patch.reverbWidth = parseOfficialParamInt32(*w);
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
    if (auto name = soundNode.prop("presetName")) patch.name = std::string(*name);
    else if (auto name2 = soundNode.prop("name")) patch.name = std::string(*name2);
    if (auto mode = soundNode.prop("mode")) patch.mode = std::string(*mode);
    if (auto poly = soundNode.prop("polyphonic")) patch.polyphonic = std::string(*poly);
    if (auto lpfM = soundNode.prop("lpfMode")) patch.lpfMode = std::string(*lpfM);
    if (auto hpfM = soundNode.prop("hpfMode")) patch.hpfMode = std::string(*hpfM);
    if (auto mfx = soundNode.prop("modFXType")) patch.modFxType = std::string(*mfx);
    if (auto vp = soundNode.prop("voicePriority")) patch.voicePriority = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*vp).value_or(1), 0, 2));
    if (auto cl = soundNode.prop("clippingAmount")) patch.clippingAmount = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*cl).value_or(0), 0, 15));
    if (auto cg = soundNode.prop("chokeGroup")) patch.chokeGroup = static_cast<std::uint8_t>(std::clamp(parseInt<int>(*cg).value_or(0), 0, 15));
    else if (patch.polyphonic == "choke") patch.chokeGroup = 1u;
    if (auto tr = soundNode.prop("transpose")) patch.soundTranspose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
    if (auto sc = soundNode.prop("sideChainSend")) patch.sidechainSend = parseOfficialParamInt32(*sc);

    if (const auto* osc1 = soundNode.firstChild("osc1")) {
        if (auto type = osc1->prop("type")) patch.osc1Type = std::string(*type);
        if (auto fileName = osc1->prop("fileName")) patch.samplePath = std::string(*fileName);
        if (auto tr = osc1->prop("transpose")) patch.osc1Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc1->prop("cents")) patch.osc1Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto lm = osc1->prop("loopMode")) patch.sampleLoopMode = std::string(*lm);
        if (auto rv = osc1->prop("reversed")) patch.sampleReversed = (*rv == "1" || *rv == "true");
        if (auto ts = osc1->prop("timeStretchEnable")) patch.timeStretchEnable = (*ts == "1" || *ts == "true");
        if (auto ta = osc1->prop("timeStretchAmount")) patch.timeStretchAmount = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ta).value_or(0), -48, 48));
        if (const auto* z = osc1->firstChild("zone")) {
            if (auto s = z->prop("startSamplePos")) patch.sampleStart = parseInt<std::uint64_t>(*s).value_or(0u);
            if (auto e = z->prop("endSamplePos")) patch.sampleEnd = parseInt<std::uint64_t>(*e).value_or(0u);
        }
        if (const auto* ranges = osc1->firstChild("sampleRanges")) parseSampleRangesNode(*ranges, patch);
    }
    if (const auto* osc2 = soundNode.firstChild("osc2")) {
        if (auto type = osc2->prop("type")) patch.osc2Type = std::string(*type);
        if (auto tr = osc2->prop("transpose")) patch.osc2Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = osc2->prop("cents")) patch.osc2Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto sy = osc2->prop("oscillatorSync")) patch.osc2Sync = (*sy == "1" || *sy == "true");
    }
    if (const auto* m1 = soundNode.firstChild("modulator1")) {
        if (auto tr = m1->prop("transpose")) patch.mod1Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = m1->prop("cents")) patch.mod1Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
    }
    if (const auto* m2 = soundNode.firstChild("modulator2")) {
        if (auto tr = m2->prop("transpose")) patch.mod2Transpose = static_cast<std::int8_t>(std::clamp(parseInt<int>(*tr).value_or(0), -48, 48));
        if (auto ct = m2->prop("cents")) patch.mod2Cents = static_cast<std::int8_t>(std::clamp(parseInt<int>(*ct).value_or(0), -50, 50));
        if (auto tm = m2->prop("toModulator1")) patch.mod2ToMod1 = (*tm == "1" || *tm == "true");
    }
    parseSoundSubNodes(soundNode, patch);
    if (const auto* params = soundNode.firstChild("defaultParams")) parseDefaultParamsNode(*params, patch);
    if (const auto* sparams = soundNode.firstChild("soundParams")) parseDefaultParamsNode(*sparams, patch);
    return patch;
}

ImportedPatchSummary parseKitPatchSummary(const XmlNode& kitNode) {
    ImportedPatchSummary patch;
    if (auto name = kitNode.prop("presetName")) patch.name = std::string(*name);
    else if (auto name2 = kitNode.prop("name")) patch.name = std::string(*name2);
    if (const auto* sel = kitNode.firstChild("selectedDrumIndex")) {
        const auto idxStr = sel->attr("value").value_or(sel->text);
        if (!idxStr.empty()) {
            patch.selectedDrumIndex = static_cast<std::uint16_t>(std::max(0, parseInt<int>(idxStr).value_or(0)));
        }
    }
    if (const auto* sources = kitNode.firstChild("soundSources")) {
        for (const auto& snd : sources->children) {
            if (snd.name == "sound" || snd.name == "drum") {
                auto sp = parseSoundPatchSummary(snd);
                if (const auto* samp = snd.firstChild("sample"); samp && sp.samplePath.empty()) {
                    if (auto fn = samp->prop("fileName")) sp.samplePath = std::string(*fn);
                }
                ImportedDrumPatch dp{};
                dp.name = sp.name;
                dp.samplePath = sp.samplePath;
                dp.sampleStart = sp.sampleStart;
                dp.sampleEnd = sp.sampleEnd;
                dp.reversed = sp.sampleReversed;
                dp.loopMode = sp.sampleLoopMode;
                dp.transpose = static_cast<std::int8_t>(std::clamp<int>(sp.soundTranspose + sp.osc1Transpose, -48, 48));
                dp.cents = sp.osc1Cents;
                dp.chokeGroup = sp.chokeGroup;
                dp.sidechainSend = sp.sidechainSend;
                dp.volume = sp.volume;
                dp.pan = sp.pan;
                dp.lpfFrequency = sp.lpfFrequency;
                dp.lpfResonance = sp.lpfResonance;
                dp.hpfFrequency = sp.hpfFrequency;
                dp.reverbAmount = sp.reverbAmount;
                dp.delayFeedback = sp.delayFeedback;
                dp.delayRate = sp.delayRate;
                dp.attack = sp.attack;
                dp.decay = sp.decay;
                dp.sustain = sp.sustain;
                dp.release = sp.release;
                patch.drumPatches.push_back(std::move(dp));
                patch.drumSamplePaths.push_back(std::move(sp.samplePath));
                patch.drumChokeGroups.push_back(sp.chokeGroup);
            } else if (snd.name == "sample") {
                ImportedDrumPatch dp{};
                dp.samplePath = std::string(snd.prop("fileName").value_or(""));
                patch.drumPatches.push_back(dp);
                patch.drumSamplePaths.push_back(std::move(dp.samplePath));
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
    if (auto ik = clipNode.prop("inKeyMode")) patch.clipInKeyMode = (*ik == "1" || *ik == "true");
    if (auto ys = clipNode.prop("yScroll")) patch.clipYScroll = parseInt<std::int32_t>(*ys).value_or(0);
    if (auto ip = clipNode.prop("isPlaying")) patch.clipIsPlaying = (*ip == "1" || *ip == "true");
    if (auto is = clipNode.prop("isSoloing")) patch.clipIsSoloing = (*is == "1" || *is == "true");
    if (auto co = clipNode.prop("colourOffset")) {
        patch.clipColourOffset = static_cast<std::int8_t>(std::clamp(parseInt<int>(*co).value_or(0), -120, 120));
    }
    if (auto ae = clipNode.prop("affectEntire")) patch.clipAffectEntire = (*ae == "1" || *ae == "true");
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
    if (const auto* kp = clipNode.firstChild("kitParams")) parseDefaultParamsNode(*kp, patch);
    if (const auto* sp = clipNode.firstChild("soundParams")) parseDefaultParamsNode(*sp, patch);
    if (clipNode.firstChild("params") || clipNode.firstChild("modKnobs")) {
        patch.hasClipOverride = true;
        diagnostics.push_back({
            DiagnosticSeverity::Info,
            DiagnosticCode::ClipPatchOverridePresent,
            "instrumentClip.params",
            "Clip-level parameter override detected; preserved as clip-level override without mutating Track base patch"});
    }
}

std::vector<core::Note> parseXmlNotesList(
    const XmlNode& notesNode,
    core::Pitch pitch,
    core::TickDuration loopLength,
    std::uint32_t& nextNoteId) {
    std::vector<core::Note> notes;
    for (const auto& nNode : notesNode.children) {
        if (nNode.name != "note") continue;
        const auto pos = parseInt<std::uint32_t>(nNode.prop("pos").value_or(""));
        const auto len = parseInt<std::uint32_t>(nNode.prop("length").value_or("1"));
        const auto vel = parseInt<std::uint32_t>(nNode.prop("velocity").value_or("64"));
        if (!pos || *pos >= loopLength.value()) continue;
        const std::uint32_t clampedVel = std::clamp<std::uint32_t>(vel.value_or(64u), 1u, 127u);
        const std::uint32_t clampedLen = std::max<std::uint32_t>(1u, len.value_or(1u));
        auto nid = core::NoteId::create(nextNoteId++);
        auto onset = core::TickPosition::create(*pos);
        auto velocity = core::Velocity::create(clampedVel);
        if (!nid || !onset || !velocity) continue;
        core::Articulation art = core::SustainedLoop{};
        if (!(*pos == 0u && clampedLen >= loopLength.value())) {
            auto dur = core::TickDuration::create(std::min<std::uint32_t>(clampedLen, loopLength.value()));
            if (!dur) continue;
            art = core::FiniteGate{*dur};
        }
        if (auto note = core::Note::create(*nid, *onset, pitch, *velocity, art, core::Always{})) {
            notes.push_back(std::move(*note));
        }
    }
    return notes;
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
