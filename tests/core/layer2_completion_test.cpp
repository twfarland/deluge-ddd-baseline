// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_input_adapter.hpp"
#include "official_xml_exporter.hpp"
#include "semantic_ui_flows.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <string>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::adapters::persistence;
using namespace deluge::adapters::io;
using namespace deluge::adapters::ui;

namespace {

TickPosition pos(std::uint32_t v) { return *TickPosition::create(v); }
TickDuration dur(std::uint32_t v) { return *TickDuration::create(v); }
AbsoluteTick tick(std::uint64_t v) { return *AbsoluteTick::create(v); }
Pitch pitch(std::int32_t v) { return *Pitch::create(v); }
Velocity vel(std::uint8_t v) { return *Velocity::create(v); }
NoteId nid(std::uint32_t v) { return *NoteId::create(v); }
ClipId cid(std::uint32_t v) { return *ClipId::create(v); }
TrackId tid(std::uint32_t v) { return *TrackId::create(v); }
DrumRowId rid(std::uint32_t v) { return *DrumRowId::create(v); }
SectionId sid(std::uint8_t v) { return *SectionId::create(v); }
RegionId regid(std::uint32_t v) { return *RegionId::create(v); }

} // namespace

TEST_GROUP(T034OfficialXmlPersistence) {};

TEST(T034OfficialXmlPersistence, SongAndArrangementFullRoundTripWithAllConditionTypes) {
    // Build a synth clip containing Always, FreshPercent, LatchedPercent, SustainedLoop,
    // plus all 35 (N, M) Iteration combinations on distinct onsets.
    std::vector<Note> synthNotes;
    std::uint32_t nextId = 1;
    synthNotes.push_back(*Note::create(nid(nextId++), pos(0), pitch(48), vel(90), SustainedLoop{}, Always{}));
    synthNotes.push_back(*Note::create(nid(nextId++), pos(0), pitch(60), vel(100), FiniteGate{dur(2)}, Always{}));
    synthNotes.push_back(*Note::create(nid(nextId++), pos(4), pitch(60), vel(105), FiniteGate{dur(2)}, FreshPercent{*Percent::create(65)}));
    synthNotes.push_back(*Note::create(nid(nextId++), pos(8), pitch(60), vel(110), FiniteGate{dur(2)}, LatchedPercent{*Percent::create(35)}));

    std::uint32_t onsetCursor = 12;
    for (std::uint32_t m = 2; m <= 8; ++m) {
        for (std::uint32_t n = 1; n <= m; ++n) {
            synthNotes.push_back(*Note::create(
                nid(nextId++), pos(onsetCursor), pitch(64), vel(95),
                FiniteGate{dur(2)}, *Iteration::create(n, m)));
            onsetCursor += 4;
        }
    }
    const auto synthClip = *Clip::create(cid(1), dur(256), synthNotes);
    const auto t1 = *Track::create(tid(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{synthClip}});

    // Kit track with two independent-length rows.
    const auto kn1 = *Note::create(nid(nextId++), pos(0), pitch(36), vel(120), FiniteGate{dur(2)}, Always{});
    const auto kn2 = *Note::create(nid(nextId++), pos(3), pitch(38), vel(115), FiniteGate{dur(1)}, *Iteration::create(2, 3));
    const auto kr1 = *KitRow::create(rid(1), pitch(36), dur(16), std::array{kn1});
    const auto kr2 = *KitRow::create(rid(2), pitch(38), dur(12), std::array{kn2});
    const auto kitClip = *KitClip::create(cid(2), dur(16), std::array{kr1, kr2});
    const auto t2 = *Track::create(tid(2), TrackKind::Kit, std::array<ClipDefinition, 1>{kitClip});

    const auto s0 = *Section::create(sid(0), 2, std::array{cid(1), cid(2)});
    const auto proj = *Project::create(std::array{t1, t2}, std::array{s0});

    const auto arr = *Arrangement::create(std::array{
        ArrangementRegion{regid(1), tid(1), cid(1), tick(0), dur(256)},
        ArrangementRegion{regid(2), tid(2), cid(2), tick(16), dur(64)}
    });

    const std::array<ImportedPatchSummary, 2> patches{
        ImportedPatchSummary{"Bass & <Lead> \"A\" 'B'", "saw", 10, 20, 800, 30, true},
        ImportedPatchSummary{"808 Kit", "", 0, 0, 0, 0, false}
    };

    auto xml = exportOfficialSongXml(proj, patches, arr, "4.1.4");
    CHECK(xml.has_value());
    CHECK(xml->find("&amp;") != std::string::npos);
    CHECK(xml->find("&lt;Lead&gt;") != std::string::npos);

    auto reimported = importOfficialSongXml(*xml);
    CHECK(reimported.has_value());
    CHECK(reimported->firmwareVersion == "4.1.4");
    CHECK_EQUAL(2, reimported->trackPatches.size());
    CHECK(reimported->trackPatches[0].name == patches[0].name);
    CHECK(reimported->trackPatches[0].osc1Type == "saw");
    CHECK_EQUAL(10, reimported->trackPatches[0].attack);
    CHECK(reimported->trackPatches[0].hasClipOverride);
    CHECK(reimported->trackPatches[1].name == "808 Kit");
    CHECK(reimported->arrangement.has_value());
    CHECK(*reimported->arrangement == arr);

    // Verify exact semantic equality of tracks, clips, kit rows, notes, and conditions.
    CHECK_EQUAL(proj.tracks().size(), reimported->project.tracks().size());
    CHECK_EQUAL(proj.sections().size(), reimported->project.sections().size());
    CHECK_EQUAL(2, reimported->project.sections()[0].maxRepeats());

    const auto& reSynth = std::get<SynthClip>(reimported->project.tracks()[0].clips()[0]).clip;
    CHECK_EQUAL(synthClip.loopLength().value(), reSynth.loopLength().value());
    CHECK_EQUAL(synthClip.notes().size(), reSynth.notes().size());
    for (std::size_t i = 0; i < synthClip.notes().size(); ++i) {
        CHECK(reSynth.notes()[i].onset() == synthClip.notes()[i].onset());
        CHECK(reSynth.notes()[i].pitch() == synthClip.notes()[i].pitch());
        CHECK(reSynth.notes()[i].velocity() == synthClip.notes()[i].velocity());
        CHECK(reSynth.notes()[i].articulation() == synthClip.notes()[i].articulation());
        CHECK(reSynth.notes()[i].condition() == synthClip.notes()[i].condition());
    }
    const auto& reKit = std::get<KitClip>(reimported->project.tracks()[1].clips()[0]);
    CHECK_EQUAL(2, reKit.rows().size());
    CHECK_EQUAL(16, reKit.rows()[0].loopLength().value());
    CHECK_EQUAL(12, reKit.rows()[1].loopLength().value());
    CHECK(reKit.rows()[1].notes()[0].condition() == Condition{*Iteration::create(2, 3)});
}

TEST(T034OfficialXmlPersistence, PresetExportersExcludeNotePatternsAndDecodeNumericEntities) {
    // CORE-002: Synth & Kit preset XML must never contain noteRows/sessionClips.
    const ImportedPatchSummary synthPatch{"Warm &#65; Pad", "analogSaw", 5, 10, 900, 25, false};
    auto synthXml = exportOfficialSynthPresetXml(synthPatch, "4.1.4");
    CHECK(synthXml.has_value());
    CHECK(synthXml->find("noteRows") == std::string::npos);
    CHECK(synthXml->find("sessionClips") == std::string::npos);
    auto synthIn = importOfficialSynthPresetXml(*synthXml);
    CHECK(synthIn.has_value());
    CHECK(synthIn->patch.name == synthPatch.name);
    CHECK(synthIn->diagnostics.empty());

    const std::array<ImportedPatchSummary, 2> kitDrums{
        ImportedPatchSummary{"Kick", "sine", 0, 5, 0, 10, false},
        ImportedPatchSummary{"Snare", "noise", 0, 12, 0, 15, false}
    };
    auto kitXml = exportOfficialKitPresetXml(kitDrums, "4.1.4");
    CHECK(kitXml.has_value());
    CHECK(kitXml->find("noteRows") == std::string::npos);
    auto kitIn = importOfficialKitPresetXml(*kitXml);
    CHECK(kitIn.has_value());
    CHECK_EQUAL(2, kitIn->drumPatches.size());
    CHECK(kitIn->drumPatches[0].name == "Kick");
    CHECK(kitIn->drumPatches[1].name == "Snare");

    // Numeric XML entities: decimal, hex, multi-byte UTF-8.
    const std::string numXml =
        "<sound firmwareVersion=\"4.1.4\" name=\"&#65;&#x42;&#38;&#x00E9;&#x1F3B5;\" />";
    auto decoded = importOfficialSynthPresetXml(numXml);
    CHECK(decoded.has_value());
    CHECK(decoded->patch.name == std::string("AB&\xC3\xA9\xF0\x9F\x8E\xB5"));

    // Invalid numeric entities must fail cleanly with MalformedXml.
    for (const char* bad : {"<sound name=\"&#0;\" />", "<sound name=\"&#xD800;\" />",
                            "<sound name=\"&#x110000;\" />", "<sound name=\"&#;\" />",
                            "<sound name=\"&#x;\" />"}) {
        auto r = importOfficialSynthPresetXml(bad);
        CHECK(!r.has_value());
        CHECK(r.error() == ImportError::MalformedXml);
    }

    // Legacy <arrangementOnlyTracks> emits explicit diagnostic warning.
    const std::string arrOnlyXml =
        "<song firmwareVersion=\"4.1.4\"><instruments /><sections /><sessionClips /><arrangementOnlyTracks /></song>";
    auto arrOnly = importOfficialSongXml(arrOnlyXml);
    CHECK(arrOnly.has_value());
    bool foundDiag = false;
    for (const auto& d : arrOnly->diagnostics) {
        if (d.code == DiagnosticCode::UnsupportedArrangementOnlyTrack) foundDiag = true;
    }
    CHECK(foundDiag);

    // Export validation errors.
    const auto emptyProj = *Project::create({}, {});
    auto capErr = exportOfficialSynthPresetXml(synthPatch, "4.1.4", 10);
    CHECK(!capErr.has_value() && capErr.error() == ExportError::ByteLimit);
    auto mismatch = exportOfficialSongXml(emptyProj, std::span{&synthPatch, 1});
    CHECK(!mismatch.has_value() && mismatch.error() == ExportError::PatchCountMismatch);
}

TEST_GROUP(T035MidiMpeInputAndClock) {};

TEST(T035MidiMpeInputAndClock, StandardVelZeroNoteOffMpeExpressionAndLiveRecorderBridge) {
    // Standard channel 1 filter + MIDI 1.0 NoteOn vel=0 -> NoteOff.
    auto stdIn = MidiMpeInputAdapter::createStandard(*MidiChannel::create(1));
    const std::array<TimedMidiMessage, 4> stdMsgs{
        TimedMidiMessage{tick(10), MidiMessageKind::NoteOn, 1, 60, 100},
        TimedMidiMessage{tick(12), MidiMessageKind::NoteOn, 2, 64, 90},  // ignored (ch 2)
        TimedMidiMessage{tick(14), MidiMessageKind::NoteOn, 1, 60, 0},   // vel 0 -> NoteOff
        TimedMidiMessage{tick(16), MidiMessageKind::Stop, 0, 0, 0}
    };
    std::vector<MidiInputEvent> events;
    CHECK(stdIn.consumeMessages(stdMsgs, events).has_value());
    CHECK_EQUAL(3, events.size());
    CHECK(std::holds_alternative<MidiInputNoteOn>(events[0]));
    CHECK(std::holds_alternative<MidiInputNoteOff>(events[1]));
    CHECK(std::get<MidiInputNoteOff>(events[1]).pitch == pitch(60));
    CHECK(std::holds_alternative<MidiInputTransport>(events[2]));

    // MPE mode: per-member pitch bend, pressure, CC74 slide, and retrigger safety.
    const MpeZoneConfig zone{*MidiChannel::create(1), *MidiChannel::create(2), *MidiChannel::create(4)};
    auto mpeIn = *MidiMpeInputAdapter::createMpe(zone);
    const std::array<TimedMidiMessage, 6> mpeMsgs{
        TimedMidiMessage{tick(100), MidiMessageKind::NoteOn, 2, 60, 100},
        TimedMidiMessage{tick(101), MidiMessageKind::PitchBend, 2, 0x00, 0x60},      // 0x3000 - 8192 = +4096
        TimedMidiMessage{tick(102), MidiMessageKind::ChannelPressure, 2, 80, 0},
        TimedMidiMessage{tick(103), MidiMessageKind::ControlChange, 2, 74, 110},
        TimedMidiMessage{tick(104), MidiMessageKind::NoteOn, 2, 62, 95},             // replaces 60 -> auto NoteOff(60)
        TimedMidiMessage{tick(108), MidiMessageKind::Stop, 0, 0, 0}
    };
    std::vector<MidiInputEvent> mpeEvents;
    CHECK(mpeIn.consumeMessages(mpeMsgs, mpeEvents).has_value());
    CHECK_EQUAL(7, mpeEvents.size());
    const auto& expr = std::get<MidiInputMpeExpression>(mpeEvents[3]);
    CHECK(expr.pitch == pitch(60));
    CHECK_EQUAL(2, expr.memberChannel);
    CHECK_EQUAL(4096, expr.pitchBend);
    CHECK_EQUAL(80, expr.pressure);
    CHECK_EQUAL(110, expr.slideCc74);
    CHECK(std::holds_alternative<MidiInputNoteOff>(mpeEvents[4]));
    CHECK(std::get<MidiInputNoteOff>(mpeEvents[4]).pitch == pitch(60));

    // Invalid MIDI data byte rejects atomically without mutating output.
    const std::size_t beforeCount = mpeEvents.size();
    const std::array<TimedMidiMessage, 1> badMsg{
        TimedMidiMessage{tick(110), MidiMessageKind::NoteOn, 2, 128, 100}
    };
    auto badRes = mpeIn.consumeMessages(badMsg, mpeEvents);
    CHECK(!badRes.has_value() && badRes.error() == MidiInputError::InvalidMidiDataByte);
    CHECK_EQUAL(beforeCount, mpeEvents.size());

    // Bridge decoded MPE events straight into LiveRecorder -> atomic single-undo NoteChangeSet!
    const auto clip = *Clip::create(cid(1), dur(16), {});
    auto rec = LiveRecorder::create(cid(1), dur(16), tick(100), dur(4), RecordingLimits{8, 16});
    auto fed = feedMidiInputToLiveRecorder(mpeEvents, rec);
    CHECK(fed.has_value());
    CHECK_EQUAL(2, rec.completed().size());
    const std::array ids{nid(1), nid(2)};
    auto cs = rec.commitToClip(clip, ids);
    CHECK(cs.has_value());
    CHECK_EQUAL(2, cs->after().notes().size());
    auto undone = cs->undo(cs->after());
    CHECK(undone.has_value() && *undone == clip);
}

TEST(T035MidiMpeInputAndClock, ExternalClockSyncExactRationalMappingWithoutDrift) {
    // TPQN = 96, 1/1 ratio -> 96/24 = exactly 4 ticks per 24-PPQN pulse.
    auto sync = *ExternalClockSync::create(*TicksPerQuarter::create(96), tick(1000), 1, 1);
    for (std::uint64_t p = 0; p < 1000; ++p) {
        auto t = sync.advancePulse();
        CHECK(t.has_value());
        CHECK_EQUAL(1000ULL + p * 4ULL, t->value());
    }
    CHECK_EQUAL(1000ULL, sync.pulseCount());

    // 3/2 ratio at TPQN=24 -> floor(p * 3 / 2) exact over 200 pulses.
    auto sync32 = *ExternalClockSync::create(*TicksPerQuarter::create(24), tick(0), 3, 2);
    for (std::uint64_t p = 0; p < 200; ++p) {
        auto t = sync32.tickForPulse(p);
        CHECK(t.has_value());
        CHECK_EQUAL((p * 3ULL) / 2ULL, t->value());
    }

    // Invalid ratio 0 rejected.
    CHECK(!ExternalClockSync::create(*TicksPerQuarter::create(24), tick(0), 0, 1).has_value());
    CHECK(!ExternalClockSync::create(*TicksPerQuarter::create(24), tick(0), 1, 0).has_value());
}

TEST_GROUP(T036SemanticUiFlows) {};

TEST(T036SemanticUiFlows, P012QuickTapVsLongHoldAndModificationCancellation) {
    const auto n = *Note::create(nid(1), pos(0), pitch(60), vel(100), FiniteGate{dur(12)}, Always{});
    const auto clip = *Clip::create(cid(1), dur(24), std::array{n});

    // 1. Quick unmodified tap (200ms <= 500ms) deletes on release and stops audition.
    {
        TimedClipViewState view{};
        auto down = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, true, 1000});
        CHECK_EQUAL(1, down.size());
        CHECK(std::holds_alternative<AuditionPitchAction>(down[0]));
        CHECK(std::get<AuditionPitchAction>(down[0]).on);

        auto up = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, false, 1200});
        CHECK_EQUAL(2, up.size());
        CHECK(std::holds_alternative<AuditionPitchAction>(up[0]));
        CHECK(!std::get<AuditionPitchAction>(up[0]).on);
        CHECK(std::holds_alternative<DeleteHeadTapAction>(up[1]));
        CHECK(std::get<DeleteHeadTapAction>(up[1]).noteId == nid(1));
    }

    // 2. Long hold (600ms > 500ms) does NOT delete on release.
    {
        TimedClipViewState view{};
        (void)handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, true, 1000});
        auto up = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, false, 1600});
        CHECK_EQUAL(1, up.size()); // only audition off, no delete!
        CHECK(std::holds_alternative<AuditionPitchAction>(up[0]));
    }

    // 3. Modification while held cancels quick-tap deletion even at 100ms!
    {
        TimedClipViewState view{};
        (void)handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, true, 1000});
        markHeldNoteModified(view);
        auto up = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, false, 1100});
        CHECK_EQUAL(1, up.size()); // only audition off, no delete!
    }

    // 4. Held head + endpoint press emits ExtendHeldNoteAction and cancels delete on release.
    {
        TimedClipViewState view{};
        (void)handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, true, 1000});
        auto ext = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{2, 0}, true, 1050});
        CHECK_EQUAL(1, ext.size());
        CHECK(std::holds_alternative<ExtendHeldNoteAction>(ext[0]));
        CHECK_EQUAL(18, std::get<ExtendHeldNoteAction>(ext[0]).newDuration.value());

        // Even if transport starts while held, release still turns off audition and does NOT delete!
        view.grid.transportRunning = true;
        auto up = handleTimedClipPad(clip, view, TimedPadEvent{PadCoord{0, 0}, false, 1100});
        CHECK_EQUAL(1, up.size());
        CHECK(std::holds_alternative<AuditionPitchAction>(up[0]));
        CHECK(!std::get<AuditionPitchAction>(up[0]).on);
    }
}

TEST(T036SemanticUiFlows, SessionArrangerKitAndToolViewsWithOledAndNumericDisplays) {
    const auto n = *Note::create(nid(1), pos(0), pitch(60), vel(100), FiniteGate{dur(6)}, Always{});
    const auto c1 = *Clip::create(cid(1), dur(24), std::array{n});
    const auto t1 = *Track::create(tid(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c1}});
    const auto s0 = *Section::create(sid(0), 2, std::array{cid(1)});
    const auto proj = *Project::create(std::array{t1}, std::array{s0});
    const auto arr = *Arrangement::create(std::array{
        ArrangementRegion{regid(1), tid(1), cid(1), tick(0), dur(48)}
    });

    // Session view: P013 mode independence + section launch + mute toggle + displays.
    SessionViewState sView{};
    sView.playbackMode = PlaybackDomainMode::Arranger;
    sView.transportRunning = true;
    sView.activeSection = sid(0);
    sView.nextLaunchBoundary = tick(24);

    const std::vector<TrackId> muted{};
    auto sGrid = renderSessionGridView(proj, sView, muted);
    CHECK(sGrid.cells[0][0] == SessionPadRole::ClipActive);
    CHECK(sGrid.cells[0][kGridCols - 1] == SessionPadRole::TrackUnmuted);

    auto launchAct = handleSessionPad(proj, sView, muted, PadCoord{0, 0}, true);
    CHECK_EQUAL(1, launchAct.size());
    CHECK(std::holds_alternative<LaunchSectionAction>(launchAct[0]));
    CHECK(std::get<LaunchSectionAction>(launchAct[0]).sectionId == sid(0));

    auto muteAct = handleSessionPad(proj, sView, muted, PadCoord{kGridCols - 1, 0}, true);
    CHECK_EQUAL(1, muteAct.size());
    CHECK(std::holds_alternative<ToggleTrackMuteAction>(muteAct[0]));
    CHECK(std::get<ToggleTrackMuteAction>(muteAct[0]).muted);

    auto sOled = renderSessionOled(proj, sView, 0);
    CHECK(sOled.title == "SESSION");
    CHECK(sOled.statusTag == "ARR-PLAY");
    auto sNum = renderSessionNumeric(sView);
    CHECK(sNum.chars == (std::array<char, 4>{'S', '0', '0', ' '}));
    CHECK(sNum.dots[3]);

    // Arranger view: grid rendering, remove occupied region, place empty region, displays.
    ArrangerViewState aView{};
    aView.ticksPerCol = 24;
    aView.transportRunning = true;
    auto aGrid = renderArrangerGridView(proj, arr, aView, tick(24));
    CHECK(aGrid.cells[0][0] == ArrangerPadRole::RegionStart);
    CHECK(aGrid.cells[0][1] == ArrangerPadRole::RegionBody);
    CHECK(aGrid.cells[0][2] == ArrangerPadRole::Empty);
    CHECK(aGrid.playheadCol.has_value() && *aGrid.playheadCol == 1);

    auto remAct = handleArrangerPad(proj, arr, aView, PadCoord{1, 0}, true);
    CHECK_EQUAL(1, remAct.size());
    CHECK(std::holds_alternative<RemoveArrangementRegionAction>(remAct[0]));

    auto addAct = handleArrangerPad(proj, arr, aView, PadCoord{3, 0}, true);
    CHECK_EQUAL(1, addAct.size());
    CHECK(std::holds_alternative<PlaceArrangementRegionAction>(addAct[0]));
    CHECK_EQUAL(72, std::get<PlaceArrangementRegionAction>(addAct[0]).start.value());

    auto aOled = renderArrangerOled(arr, aView);
    CHECK(aOled.title == "ARRANGER");
    auto aNum = renderArrangerNumeric(aView);
    CHECK(aNum.chars == (std::array<char, 4>{'A', 'R', 'R', ' '}));

    // Tools + Kit row mute + OLED/7-seg numeric displays.
    TimedClipViewState tView{};
    auto xscrAct = handleToolCommand(tView, ToolCommandKind::ToggleCrossScreen);
    CHECK(std::holds_alternative<ToggleCrossScreenAction>(xscrAct));
    CHECK(renderToolNumeric(tView).chars == (std::array<char, 4>{'X', 'S', 'C', 'R'}));

    auto recAct = handleToolCommand(tView, ToolCommandKind::ToggleLiveRecord);
    CHECK(std::holds_alternative<ToggleLiveRecordAction>(recAct));
    CHECK(renderToolNumeric(tView).chars == (std::array<char, 4>{'R', 'E', 'C', ' '}));
    CHECK(renderToolOled(tView).title == "LIVE REC");

    auto paramNum = renderToolNumeric(tView, *ParameterId::create(7));
    CHECK(paramNum.chars == (std::array<char, 4>{'P', '0', '0', '7'}));

    auto kitMute = handleKitRowMutePad(tid(2), cid(2), rid(1), false);
    CHECK(std::holds_alternative<ToggleDrumRowMuteAction>(kitMute));
    CHECK(std::get<ToggleDrumRowMuteAction>(kitMute).muted);
}
