#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Official 4.x Deluge XML Tag-Coverage & Parity Gap Auditor.

Scans Official Deluge /SONGS/*.XML, /SYNTHS/*.XML, and /KITS/*.XML files (or a
directory tree) and reports every XML element and attribute classified against
the exact schema currently imported by
`src/adapters/persistence/official_xml_importer.cpp`.

Usage:
  python scripts/rethink/audit_song_xml.py <path-to-xml-or-dir> [--json] [--strict]
"""

from __future__ import annotations

import argparse
import json
import sys
import xml.etree.ElementTree as ET
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable

# Exact elements and attributes parsed by src/adapters/persistence/official_xml_importer.cpp
SUPPORTED_ELEMENTS: frozenset[str] = frozenset({
    "song",
    "instruments",
    "sound",
    "kit",
    "midiChannel",
    "cvChannel",
    "audioTrack",
    "soundSources",
    "osc1",
    "osc2",
    "sampleRanges",
    "sampleRange",
    "zone",
    "unison",
    "arpeggiator",
    "patchCables",
    "patchCable",
    "defaultParams",
    "modeNotes",
    "sections",
    "section",
    "sessionClips",
    "instrumentClip",
    "noteRows",
    "noteRow",
    "arrangement",
    "region",
    "clipInstances",
    "clipInstance",
    "lfo1",
    "lfo2",
    "delay",
    "reverb",
    "compressor",
    "sidechain",
    "modFX",
    "equalizer",
    "drum",
    "modKnobs",
    "modKnob",
    "params",
    "param",
    "automation",
    "audioClip",
    "selectedDrumIndex",
    "sample",
    "midi",
    "gate",
    "soundParams",
    "kitParams",
    "songParams",
    "envelope1",
    "envelope2",
    "lpf",
    "hpf",
    "modeNote",
    "tracks",
    "track",
    "notes",
    "note",
})

SUPPORTED_ATTRIBUTES: frozenset[str] = frozenset({
    "song.firmwareVersion",
    "song.timePerTimerTick",
    "song.timerTickFraction",
    "song.inputTickMagnitude",
    "song.insideWorldTickMagnitude",
    "song.swingAmount",
    "song.swingInterval",
    "song.rootNote",
    "song.key",
    "song.scale",
    "song.inKeyMode",
    "song.xScroll",
    "song.xZoom",
    "sound.firmwareVersion",
    "sound.name",
    "sound.presetName",
    "sound.presetSlot",
    "sound.presetSubSlot",
    "sound.mode",
    "sound.polyphonic",
    "sound.lpfMode",
    "sound.hpfMode",
    "sound.modFXType",
    "sound.voicePriority",
    "sound.clippingAmount",
    "sound.chokeGroup",
    "osc1.timeStretchAmount",
    "lfo1.type",
    "lfo1.syncLevel",
    "lfo2.type",
    "lfo2.syncLevel",
    "delay.pingPong",
    "delay.analog",
    "delay.syncLevel",
    "reverb.roomSize",
    "reverb.damp",
    "reverb.width",
    "sidechain.syncLevel",
    "compressor.syncLevel",
    "defaultParams.modulator1Amount",
    "defaultParams.modulator2Amount",
    "defaultParams.carrier1Feedback",
    "defaultParams.carrier2Feedback",
    "noteRow.noteData",
    "clipInstance.pos",
    "clipInstance.length",
    "clipInstance.clipCode",
    "kit.firmwareVersion",
    "kit.name",
    "kit.presetName",
    "kit.presetSlot",
    "kit.presetSubSlot",
    "midiChannel.name",
    "midiChannel.channel",
    "cvChannel.name",
    "cvChannel.channel",
    "audioTrack.name",
    "audioTrack.fileName",
    "osc1.type",
    "osc1.fileName",
    "osc1.transpose",
    "osc1.cents",
    "osc1.loopMode",
    "osc1.reversed",
    "osc1.timeStretchEnable",
    "osc2.type",
    "osc2.transpose",
    "osc2.cents",
    "osc2.oscillatorSync",
    "sampleRange.fileName",
    "sampleRange.rangeTopNote",
    "sampleRange.transpose",
    "zone.startSamplePos",
    "zone.endSamplePos",
    "unison.num",
    "unison.detune",
    "unison.stereoSpread",
    "arpeggiator.mode",
    "arpeggiator.numOctaves",
    "patchCable.source",
    "patchCable.destination",
    "patchCable.amount",
    "defaultParams.env1Attack",
    "defaultParams.env1Decay",
    "defaultParams.env1Sustain",
    "defaultParams.env1Release",
    "defaultParams.env2Attack",
    "defaultParams.env2Decay",
    "defaultParams.env2Sustain",
    "defaultParams.env2Release",
    "defaultParams.lpfFrequency",
    "defaultParams.lpfResonance",
    "defaultParams.hpfFrequency",
    "defaultParams.hpfResonance",
    "defaultParams.lfo1Rate",
    "defaultParams.lfo2Rate",
    "defaultParams.oscAVolume",
    "defaultParams.oscBVolume",
    "defaultParams.noiseVolume",
    "defaultParams.portamento",
    "defaultParams.volume",
    "defaultParams.pan",
    "defaultParams.reverbAmount",
    "defaultParams.delayFeedback",
    "defaultParams.delayRate",
    "defaultParams.modFXRate",
    "defaultParams.modFXDepth",
    "defaultParams.bitcrushAmount",
    "defaultParams.sampleRateReduction",
    "defaultParams.bass",
    "defaultParams.treble",
    "defaultParams.compressorShape",
    "defaultParams.sidechainSend",
    "defaultParams.arpeggiatorGate",
    "defaultParams.arpeggiatorRate",
    "section.id",
    "section.numRepeats",
    "equalizer.bass",
    "equalizer.treble",
    "equalizer.bassFrequency",
    "equalizer.trebleFrequency",
    "compressor.attack",
    "compressor.release",
    "compressor.volume",
    "compressor.shape",
    "envelope1.attack",
    "envelope1.decay",
    "envelope1.sustain",
    "envelope1.release",
    "envelope2.attack",
    "envelope2.decay",
    "envelope2.sustain",
    "envelope2.release",
    "lpf.frequency",
    "lpf.resonance",
    "hpf.frequency",
    "hpf.resonance",
    "delay.rate",
    "delay.feedback",
    "instrumentClip.midiChannel",
    "instrumentClip.cvChannel",
    "instrumentClip.instrumentPresetSlot",
    "instrumentClip.instrumentPresetSubSlot",
    "instrumentClip.length",
    "instrumentClip.section",
    "instrumentClip.instrumentPresetName",
    "instrumentClip.inKeyMode",
    "instrumentClip.yScroll",
    "instrumentClip.isPlaying",
    "instrumentClip.isSoloing",
    "instrumentClip.colourOffset",
    "instrumentClip.affectEntire",
    "audioClip.trackName",
    "audioClip.length",
    "audioClip.section",
    "audioClip.filePath",
    "modKnob.controlsParam",
    "modKnob.patchAmountFromSource",
    "param.name",
    "param.value",
    "selectedDrumIndex.value",
    "sample.fileName",
    "midi.channel",
    "midi.note",
    "gate.channel",
    "noteRow.y",
    "noteRow.drumIndex",
    "noteRow.muted",
    "noteRow.colourOffset",
    "noteRow.length",
    "noteRow.noteDataWithLift",
    "region.id",
    "region.trackId",
    "region.clipId",
    "region.start",
    "region.length",
})

# Remaining Official 4.x legacy elements diagnosed rather than hydrated
OFFICIAL_4X_GAP_ELEMENTS: frozenset[str] = frozenset({
    "arrangementOnlyTracks",
})

OFFICIAL_4X_GAP_ATTRIBUTES: frozenset[str] = frozenset()

# Community-firmware-only tags/attributes deliberately excluded per docs/rethink/scope.md
COMMUNITY_EXCLUDED_NAMES: frozenset[str] = frozenset({
    "sessionLayout",
    "gridLayout",
    "chordKeyboard",
    "noteDataWithSplitProb",
    "noteDataWithIteranceAndFill",
    "dx7",
    "communityFeatures",
    "grain",
    "warbler",
    "tableTop",
    "automationView",
    "velocityView",
    "performanceView",
    "macros",
    "midiFollow",
})


@dataclass
class AuditReport:
    files_scanned: int = 0
    parse_errors: list[str] = field(default_factory=list)
    firmware_versions: Counter[str] = field(default_factory=Counter)
    supported_elements: Counter[str] = field(default_factory=Counter)
    supported_attributes: Counter[str] = field(default_factory=Counter)
    official_gap_elements: Counter[str] = field(default_factory=Counter)
    official_gap_attributes: Counter[str] = field(default_factory=Counter)
    community_excluded: Counter[str] = field(default_factory=Counter)
    unknown_elements: Counter[str] = field(default_factory=Counter)
    unknown_attributes: Counter[str] = field(default_factory=Counter)

    @property
    def official_supported_total(self) -> int:
        return sum(self.supported_elements.values()) + sum(self.supported_attributes.values())

    @property
    def official_gap_total(self) -> int:
        return sum(self.official_gap_elements.values()) + sum(self.official_gap_attributes.values())

    @property
    def coverage_percent(self) -> float:
        denom = self.official_supported_total + self.official_gap_total
        if denom == 0:
            return 100.0
        return 100.0 * self.official_supported_total / denom

    def to_dict(self) -> dict:
        return {
            "files_scanned": self.files_scanned,
            "parse_errors": list(self.parse_errors),
            "firmware_versions": dict(self.firmware_versions.most_common()),
            "official_supported_occurrences": self.official_supported_total,
            "official_gap_occurrences": self.official_gap_total,
            "official_coverage_percent": round(self.coverage_percent, 2),
            "supported_elements": dict(self.supported_elements.most_common()),
            "supported_attributes": dict(self.supported_attributes.most_common()),
            "official_gap_elements": dict(self.official_gap_elements.most_common()),
            "official_gap_attributes": dict(self.official_gap_attributes.most_common()),
            "community_excluded": dict(self.community_excluded.most_common()),
            "unknown_elements": dict(self.unknown_elements.most_common()),
            "unknown_attributes": dict(self.unknown_attributes.most_common()),
        }


def _strip_ns(tag: str) -> str:
    if "}" in tag:
        return tag.rsplit("}", 1)[1]
    return tag


def audit_xml_string(xml_text: str, source_name: str, report: AuditReport) -> None:
    report.files_scanned += 1
    cleaned = xml_text
    # Official 1.x/2.x Deluge XML places <firmwareVersion> before <song>/<sound>/<kit>.
    for root_tag in ("<song", "<sound", "<kit"):
        if "<firmwareVersion>" in cleaned[:300] and root_tag in cleaned[:500]:
            cleaned = '<?xml version="1.0" encoding="UTF-8"?>\n' + cleaned[cleaned.index(root_tag):]
            break
    try:
        root = ET.fromstring(cleaned)
    except ET.ParseError as exc:
        report.parse_errors.append(f"{source_name}: {exc}")
        return

    fw = root.attrib.get("firmwareVersion")
    if fw:
        report.firmware_versions[fw] += 1

    for elem in root.iter():
        tag = _strip_ns(elem.tag)
        if tag in COMMUNITY_EXCLUDED_NAMES:
            report.community_excluded[f"<{tag}>"] += 1
        elif tag in SUPPORTED_ELEMENTS:
            report.supported_elements[tag] += 1
        elif tag in OFFICIAL_4X_GAP_ELEMENTS:
            report.official_gap_elements[tag] += 1
        else:
            report.unknown_elements[tag] += 1

        for attr_name in elem.attrib:
            key = f"{tag}.{attr_name}"
            if attr_name in COMMUNITY_EXCLUDED_NAMES:
                report.community_excluded[key] += 1
            elif key in SUPPORTED_ATTRIBUTES:
                report.supported_attributes[key] += 1
            elif key in OFFICIAL_4X_GAP_ATTRIBUTES:
                report.official_gap_attributes[key] += 1
            else:
                report.unknown_attributes[key] += 1


def discover_xml_files(paths: Iterable[Path]) -> list[Path]:
    found: list[Path] = []
    for p in paths:
        if p.is_file():
            found.append(p)
        elif p.is_dir():
            for f in sorted(p.rglob("*")):
                if f.is_file() and f.suffix.lower() == ".xml" and not f.name.startswith("._"):
                    found.append(f)
    return found


def audit_paths(paths: Iterable[Path]) -> AuditReport:
    report = AuditReport()
    for xml_path in discover_xml_files(paths):
        text = xml_path.read_text(encoding="utf-8", errors="replace")
        audit_xml_string(text, str(xml_path), report)
    return report


def format_markdown_report(report: AuditReport) -> str:
    lines = [
        "# Official 4.x XML Parity Audit Report",
        "",
        f"- **Files scanned:** {report.files_scanned}",
        f"- **Parse errors:** {len(report.parse_errors)}",
        f"- **Official 4.x tag/attr coverage (known schema):** {report.coverage_percent:.1f}% "
        f"({report.official_supported_total} supported / {report.official_gap_total} official gaps)",
    ]
    if report.firmware_versions:
        fws = ", ".join(f"`{k}` ({v})" for k, v in report.firmware_versions.most_common())
        lines.append(f"- **Firmware versions seen:** {fws}")
    lines.append("")

    if report.parse_errors:
        lines.append("## Parse Errors")
        for err in report.parse_errors:
            lines.append(f"- {err}")
        lines.append("")

    if report.official_gap_elements or report.official_gap_attributes:
        lines.append("## Official 4.x Parity Gaps (Ranked by Frequency)")
        combined = Counter()
        for k, v in report.official_gap_elements.items():
            combined[f"<{k}>"] += v
        for k, v in report.official_gap_attributes.items():
            combined[k] += v
        for item, count in combined.most_common(40):
            lines.append(f"- `{item}`: {count}")
        lines.append("")

    if report.community_excluded:
        lines.append("## Community Extensions Excluded (Out of Official 4.x Scope)")
        for item, count in report.community_excluded.most_common(25):
            lines.append(f"- `{item}`: {count}")
        lines.append("")

    if report.unknown_elements or report.unknown_attributes:
        lines.append("## Unclassified XML Tags/Attributes (Inspect for Official 4.x Relevance)")
        combined = Counter()
        for k, v in report.unknown_elements.items():
            combined[f"<{k}>"] += v
        for k, v in report.unknown_attributes.items():
            combined[k] += v
        for item, count in combined.most_common(30):
            lines.append(f"- `{item}`: {count}")
        lines.append("")

    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Audit Deluge Official 4.x XML songs/presets for importer parity gaps."
    )
    parser.add_argument("paths", nargs="+", type=Path, help="XML files or directories (e.g. backup /SONGS)")
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Exit non-zero if any Official 4.x gap or parse error is found",
    )
    args = parser.parse_args(argv)

    missing = [str(p) for p in args.paths if not p.exists()]
    if missing:
        print(f"error: path(s) not found: {', '.join(missing)}", file=sys.stderr)
        return 2

    report = audit_paths(args.paths)
    if args.json:
        print(json.dumps(report.to_dict(), indent=2))
    else:
        print(format_markdown_report(report))

    if args.strict and (report.parse_errors or report.official_gap_total > 0):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
