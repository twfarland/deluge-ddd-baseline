// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_input_adapter.hpp"
#include "official_xml_exporter.hpp"
#include "semantic_ui_flows.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deluge::core;
using namespace deluge::adapters::persistence;
using namespace deluge::adapters::io;
using namespace deluge::adapters::ui;

namespace {
void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
} // namespace

int main() {
    try {
        // 1. External 24-PPQN MIDI Clock + MPE Keyboard Input -> LiveRecorder -> Clip
        auto clockSync = *ExternalClockSync::create(*TicksPerQuarter::create(24), *AbsoluteTick::create(0), 1, 1);
        const auto t0 = *clockSync.tickForPulse(0);
        const auto t4 = *clockSync.tickForPulse(4);
        const auto t8 = *clockSync.tickForPulse(8);
        const auto t12 = *clockSync.tickForPulse(12);
        require(t0.value() == 0 && t4.value() == 4 && t8.value() == 8 && t12.value() == 12, "exact 24-PPQN sync");

        const MpeZoneConfig mpeZone{*MidiChannel::create(1), *MidiChannel::create(2), *MidiChannel::create(5)};
        auto midiIn = *MidiMpeInputAdapter::createMpe(mpeZone);
        const std::array<TimedMidiMessage, 6> incoming{
            TimedMidiMessage{t0, MidiMessageKind::Start, 0, 0, 0},
            TimedMidiMessage{t0, MidiMessageKind::NoteOn, 2, 60, 100},
            TimedMidiMessage{t4, MidiMessageKind::PitchBend, 2, 0x00, 0x50},
            TimedMidiMessage{t4, MidiMessageKind::NoteOn, 2, 60, 0}, // MIDI 1.0 vel-0 NoteOff
            TimedMidiMessage{t8, MidiMessageKind::NoteOn, 3, 64, 110},
            TimedMidiMessage{t12, MidiMessageKind::Stop, 0, 0, 0}
        };
        std::vector<MidiInputEvent> decodedIn;
        require(midiIn.consumeMessages(incoming, decodedIn).has_value(), "MPE input decode");

        const auto emptySynth = *Clip::create(*ClipId::create(1), *TickDuration::create(16), {});
        auto rec = LiveRecorder::create(
            *ClipId::create(1), *TickDuration::create(16), t0, *TickDuration::create(4), RecordingLimits{8, 16});
        require(feedMidiInputToLiveRecorder(decodedIn, rec).has_value(), "MIDI -> LiveRecorder");
        const std::array recIds{*NoteId::create(1), *NoteId::create(2)};
        auto recCommit = rec.commitToClip(emptySynth, recIds);
        require(recCommit.has_value() && recCommit->after().notes().size() == 2, "atomic LiveRecorder commit");

        // 2. Semantic UI flow (P012 quick-tap, OLED & 7-seg numeric displays)
        TimedClipViewState uiState{};
        auto recToggle = handleToolCommand(uiState, ToolCommandKind::ToggleLiveRecord);
        require(std::holds_alternative<ToggleLiveRecordAction>(recToggle), "tool toggle live rec");
        require(renderToolNumeric(uiState).chars == (std::array<char, 4>{'R', 'E', 'C', ' '}), "7-seg REC");
        require(renderToolOled(uiState).title == "LIVE REC", "OLED LIVE REC");

        // Assemble multi-track Project (Synth + Kit) and Arrangement
        const auto t1 = *Track::create(
            *TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{recCommit->after()}});
        const auto kn = *Note::create(
            *NoteId::create(10), *TickPosition::create(0), *Pitch::create(36),
            *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, *Iteration::create(1, 2));
        const auto kr = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(8), std::array{kn});
        const auto kc = *KitClip::create(*ClipId::create(2), *TickDuration::create(16), std::array{kr});
        const auto t2 = *Track::create(*TrackId::create(2), TrackKind::Kit, std::array<ClipDefinition, 1>{kc});
        const auto sec0 = *Section::create(*SectionId::create(0), 2, std::array{*ClipId::create(1), *ClipId::create(2)});
        const auto proj = *Project::create(std::array{t1, t2}, std::array{sec0});
        const auto arr = *Arrangement::create(std::array{
            ArrangementRegion{*RegionId::create(1), *TrackId::create(1), *ClipId::create(1), t0, *TickDuration::create(32)}
        });

        // 3. Export to Official 4.1.4 XML + Synth Preset (CORE-002) -> Re-import and verify equality
        const std::array<ImportedPatchSummary, 2> patches{
            ImportedPatchSummary{"Lead & Pad", "saw", 5, 15, 800, 20, false},
            ImportedPatchSummary{"Drums", "", 0, 0, 0, 0, false}
        };
        auto songXml = exportOfficialSongXml(proj, patches, arr, "4.1.4");
        require(songXml.has_value(), "XML song export");
        auto presetXml = exportOfficialSynthPresetXml(patches[0], "4.1.4");
        require(presetXml.has_value() && presetXml->find("noteRows") == std::string::npos, "CORE-002 preset export");

        auto loaded = importOfficialSongXml(*songXml);
        require(loaded.has_value() && loaded->arrangement.has_value() && *loaded->arrangement == arr, "XML song round-trip");
        require(loaded->trackPatches[0].name == "Lead & Pad", "XML entity round-trip");

        // 4. Run zero-alloc RtProjectScheduler on re-imported Project -> MIDI MPE + CV/Gate outputs
        auto sched = *RtProjectScheduler::create(loaded->project, 8, 32);
        require(sched.startFromStopped(t0, *SectionId::create(0)).has_value(), "RT scheduler start");

        std::vector<TrackTimedEvent> stepBuf(32, TrackTimedEvent{
            *TrackId::create(1), *ClipId::create(1), std::nullopt,
            TimedEvent{t0, EventKind::Off, {*ActivationId::create(1), *NoteId::create(1), t0},
                       *Pitch::create(0), *Velocity::create(1)}});
        auto stepRes = sched.stepInto(t0, *AbsoluteTick::create(16), {}, stepBuf, {32, 8, 32});
        require(stepRes.has_value() && stepRes->eventCount > 0, "RT scheduler step");

        // Filter Track 1 synth events -> MPE output + 1V/Oct CV/Gate output
        std::vector<TrackTimedEvent> synthEvents;
        for (std::size_t i = 0; i < stepRes->eventCount; ++i) {
            if (stepBuf[i].track == *TrackId::create(1)) synthEvents.push_back(stepBuf[i]);
        }
        auto mpeOut = *MidiMpeAdapter::createMpe(mpeZone);
        std::vector<TimedMidiMessage> outMidi;
        require(mpeOut.consumeEvents(synthEvents, outMidi).has_value(), "MPE output");
        require(outMidi.size() == 4, "2 recorded notes -> 4 MIDI On/Off messages");

        auto cvOut = *CvGateAdapter::create(1, CvCalibration{});
        std::vector<CvGateEvent> outCv;
        require(cvOut.consumeEvents(synthEvents, outCv).has_value(), "CV/Gate output");
        require(outCv.size() == 4, "2 recorded notes -> 4 CV/Gate transitions");
        require(outCv[0].gateHigh && outCv[0].pitchMillivolts == 3000, "C4 (60) = 3.000V");

        std::cout << "CoreLayer2Play: MIDI/MPE input -> LiveRecorder -> UI/OLED/7-seg -> XML export/import -> RT scheduler -> "
                  << outMidi.size() << " MIDI + " << outCv.size() << " CV events verified\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
