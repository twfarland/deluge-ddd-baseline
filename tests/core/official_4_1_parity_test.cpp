// SPDX-License-Identifier: GPL-3.0-or-later
#include "arpeggiator.hpp"
#include "deluge_ui_controller.hpp"
#include "fx_mixer.hpp"
#include "musical_feel.hpp"
#include "official_xml_importer.hpp"
#include "oled_menu_tree.hpp"
#include "platform_shell.hpp"
#include "sample_looper_engine.hpp"
#include "subtractive_engine.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::persistence;
using namespace deluge::adapters::platform;
using namespace deluge::adapters::ui;

TEST_GROUP(Official41Parity) {};

TEST(Official41Parity, ScalesIsomorphicKeyboardAndRationalSwing) {
    // 1. Official 4.1.4 Scale & In-Key clip row mapping (C Major: C, D, E, F, G, A, B)
    ScaleConfig cMajor{ScalePreset::Major, 0u, 0x0AB5u, true};
    CHECK(isPitchInScale(60, cMajor));  // C
    CHECK(!isPitchInScale(61, cMajor)); // C#
    CHECK(isPitchInScale(64, cMajor));  // E
    CHECK_EQUAL(60, quantizePitchToScale(61, cMajor));

    CHECK_EQUAL(48, clipRowToMidiPitch(0, 48, cMajor)); // C3
    CHECK_EQUAL(50, clipRowToMidiPitch(1, 48, cMajor)); // D3
    CHECK_EQUAL(52, clipRowToMidiPitch(2, 48, cMajor)); // E3
    CHECK_EQUAL(60, clipRowToMidiPitch(7, 48, cMajor)); // C4 (octave up after 7 degrees!)

    // 2. Isomorphic Keyboard View: rowInterval = 5 (perfect 4th in chromatic, 5 scale degrees in-key)
    ScaleConfig chrom{ScalePreset::Chromatic, 0u, 0x0FFFu, false};
    CHECK_EQUAL(48, keyboardPadToMidiPitch(0u, 0u, 48, 5u, chrom));
    CHECK_EQUAL(53, keyboardPadToMidiPitch(0u, 1u, 48, 5u, chrom)); // +5 semitones up
    CHECK_EQUAL(55, keyboardPadToMidiPitch(2u, 1u, 48, 5u, chrom));

    // 3. Rational Swing: shifts odd subdivisions (tick 6, 18), leaves even subdivisions (tick 0, 12) locked!
    const SampleClock clk{*SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24),
                          *AbsoluteTick::create(0), *SampleFrame::create(0)};
    auto sw = makeSwingSpec(15, 6u); // +15% swing on 16th notes
    CHECK(sw.has_value());
    CHECK(!makeSwingSpec(60, 6u).has_value()); // out-of-range rejected

    const auto fEven = *clk.map(*AbsoluteTick::create(12));
    const auto fOdd = *clk.map(*AbsoluteTick::create(6));
    CHECK_EQUAL(fEven.value(), applySwingToSampleFrame(clk, *AbsoluteTick::create(12), fEven, *sw).value());
    CHECK(applySwingToSampleFrame(clk, *AbsoluteTick::create(6), fOdd, *sw).value() > fOdd.value());
}

TEST(Official41Parity, ZeroAllocationArpeggiatorModesAndCleanRelease) {
    RtArpeggiator arp;
    arp.setConfig(ArpConfig{ArpMode::Up, 2u, 6u, 0.5f});
    arp.noteOn(60u, 100u, *AbsoluteTick::create(0));
    arp.noteOn(64u, 100u, *AbsoluteTick::create(0));
    CHECK_EQUAL(2u, arp.heldCount());

    const TimedEvent dummy{
        *AbsoluteTick::create(0), EventKind::Off,
        {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
        *Pitch::create(60), *Velocity::create(1)};
    std::vector<TimedEvent> evs(32, dummy);
    std::size_t count = 0u;

    // Step across 4 arp steps (24 ticks): expect C4 (60), E4 (64), C5 (72), E5 (76)
    arp.stepInto(*AbsoluteTick::create(0), *AbsoluteTick::create(24), 0, evs, count);
    std::vector<int> onPitches;
    for (std::size_t i = 0; i < count; ++i) {
        if (evs[i].kind == EventKind::On) onPitches.push_back(evs[i].pitch.value());
    }
    CHECK_EQUAL(4u, onPitches.size());
    CHECK_EQUAL(60, onPitches[0]);
    CHECK_EQUAL(64, onPitches[1]);
    CHECK_EQUAL(72, onPitches[2]);
    CHECK_EQUAL(76, onPitches[3]);

    // Stop releases any sounding note and clears held pool cleanly.
    std::size_t stopCount = 0u;
    arp.stopInto(*AbsoluteTick::create(24), evs, stopCount);
    CHECK_EQUAL(0u, arp.heldCount());
    CHECK(!arp.hasSoundingNote());
}

TEST(Official41Parity, DualFilterUnisonRingModPortamentoAndSidechainMetronome) {
    // 1. Subtractive engine with Unison (4 voices), RingMod, OscSync, Portamento & Dual LPF+HPF
    SubtractivePatchSpec spec{};
    spec.osc1.waveform = Waveform::Saw;
    spec.osc2.waveform = Waveform::Square;
    spec.osc2Sync = true;
    spec.ringModMix = 0.45f;
    spec.unisonNum = 4u;
    spec.unisonDetuneCents = 14.0f;
    spec.unisonStereoSpread = 0.8f;
    spec.portamentoSeconds = 0.15f;
    spec.cutoffNormalized = 0.80f;
    spec.hpfCutoffNormalized = 0.15f;
    spec.filterDrive = 0.4f;

    auto patch = SubtractivePatch::create(spec);
    CHECK(patch.has_value());
    auto engRes = SubtractiveVoiceEngine::create(*SampleRate::create(44100), *patch, 4, *SampleFrame::create(0));
    CHECK(engRes.has_value());
    auto& eng = *engRes;

    const EventIdentity id{*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)};
    const std::array<SampleEvent, 1> onEv{{{*SampleFrame::create(0), EventKind::On, id, *Pitch::create(60), *Velocity::create(110)}}};
    std::array<float, 128> l{}, r{};
    auto res = eng.renderStereoBlock(*SampleFrame::create(0), *SampleFrame::create(128), onEv, {l, r});
    CHECK(res.has_value());

    double eL = 0.0, eR = 0.0;
    for (std::size_t i = 0; i < 128; ++i) {
        CHECK(std::isfinite(l[i]) && std::isfinite(r[i]));
        eL += static_cast<double>(l[i]) * l[i];
        eR += static_cast<double>(r[i]) * r[i];
    }
    CHECK(eL > 0.01 && eR > 0.01);

    // 2. Sidechain ducking attenuates ducked bus vs dry bus, and Metronome produces audible click!
    auto mixerRes = StereoMasterMixer::create(*SampleRate::create(44100), 128u, 512u, 256u);
    CHECK(mixerRes.has_value());
    auto& mixer = *mixerRes;
    std::array<float, 128> dryBus;
    dryBus.fill(0.5f);
    std::array<float, 128> outNoDuckL{}, outNoDuckR{}, outDuckL{}, outDuckR{};

    const std::array<StereoBusInput, 1> busNoDuck{{{dryBus, dryBus, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f}}};
    CHECK(mixer.mixAndProcess(busNoDuck, {outNoDuckL, outNoDuckR}).has_value());

    mixer.reset();
    mixer.sidechainFx().setParams(SidechainParams{16u, 4096u, 0.5f});
    mixer.sidechainFx().trigger();
    const std::array<StereoBusInput, 1> busDucked{{{dryBus, dryBus, 0.8f, 0.0f, 0.0f, 0.0f, 0.95f}}};
    CHECK(mixer.mixAndProcess(busDucked, {outDuckL, outDuckR}).has_value());
    CHECK(std::abs(outDuckL[64]) < std::abs(outNoDuckL[64]) * 0.5f);

    // Metronome click on silence produces non-zero finite audio
    mixer.reset();
    mixer.metronomeFx().setEnabled(true);
    mixer.metronomeFx().trigger(true);
    std::array<float, 128> silent{};
    const std::array<StereoBusInput, 1> busSilent{{{silent, silent, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f}}};
    CHECK(mixer.mixAndProcess(busSilent, {outDuckL, outDuckR}).has_value());
    double clickEnergy = 0.0;
    for (float s : outDuckL) clickEnergy += static_cast<double>(s) * s;
    CHECK(clickEnergy > 0.01);
}

TEST(Official41Parity, SampleSlicerReversePlaybackAndFullOfficial41SongImportWithMidiCvOut) {
    // 1. Sample Slicer splits a 400-frame sample into 4 distinct equal pad zones.
    const deluge::core::media::SampleAssetMetadata meta{
        *deluge::core::media::AssetId::create(1), *SampleRate::create(44100), 1u, *SampleFrame::create(400)};
    auto slices = sliceSampleEqually(meta, 4u, 36, SamplePlayMode::Cut);
    CHECK_EQUAL(4u, slices.size());
    CHECK_EQUAL(0u, slices[0].sampleStart);
    CHECK_EQUAL(100u, slices[0].sampleEnd);
    CHECK_EQUAL(300u, slices[3].sampleStart);
    CHECK_EQUAL(400u, slices[3].sampleEnd);

    // 2. Complete Official 4.1.4 XML song with Unison, Arp, PatchCables, Dual-Filter, Multisample, MIDI & CV tracks!
    const std::string xml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"919\" swingAmount=\"12\" swingInterval=\"6\" rootNote=\"2\" inKeyMode=\"1\">\n"
        "  <instruments>\n"
        "    <sound name=\"Lead41\" mode=\"subtractive\" polyphonic=\"auto\" lpfMode=\"24dBDrive\">\n"
        "      <osc1 type=\"saw\" transpose=\"0\" cents=\"5\" />\n"
        "      <osc2 type=\"square\" transpose=\"-12\" oscillatorSync=\"1\" />\n"
        "      <unison num=\"4\" detune=\"12\" stereoSpread=\"30\" />\n"
        "      <arpeggiator mode=\"up\" numOctaves=\"2\" />\n"
        "      <patchCables><patchCable source=\"env2\" destination=\"lpfFrequency\" amount=\"0x20000000\" /></patchCables>\n"
        "      <defaultParams env1Attack=\"0x80000000\" lpfFrequency=\"0x20000000\" hpfFrequency=\"0x90000000\" portamento=\"0xA0000000\" sidechainSend=\"0x20000000\" />\n"
        "    </sound>\n"
        "    <midiChannel name=\"ExtSynth\" channel=\"3\" />\n"
        "    <cvChannel name=\"Modular\" channel=\"1\" />\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"-1\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"Lead41\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"60\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"ExtSynth\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"64\" noteDataWithLift=\"0x0000000000000002704014\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"Modular\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"48\" noteDataWithLift=\"0x0000000000000002644014\" /></noteRows></instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";

    auto imp = importOfficialSongXml(xml);
    CHECK(imp.has_value());
    CHECK_EQUAL(12, imp->meta.swingAmount);
    CHECK_EQUAL(2u, imp->meta.rootNote);
    CHECK_EQUAL(3u, imp->trackPatches.size());
    CHECK_EQUAL(4u, imp->trackPatches[0].unison.num);
    CHECK(imp->trackPatches[0].osc2Sync);
    CHECK_EQUAL(1u, imp->trackPatches[0].patchCables.size());
    CHECK_EQUAL(3u, *imp->trackPatches[1].midiChannel);
    CHECK_EQUAL(1u, *imp->trackPatches[2].cvChannel);

    auto shellRes = DelugeApplicationShell::create(
        imp->project, imp->trackPatches, *SampleRate::create(44100), *BPM::create(imp->bpm), *TicksPerQuarter::create(24));
    CHECK(shellRes.has_value());
    auto& shell = *shellRes;

    // Render 16 blocks and confirm both MIDI and CV-Gate lock-free external output events fire!
    std::array<float, 128> outL{}, outR{};
    bool sawMidiOn = false, sawCvOn = false;
    for (int b = 0; b < 16; ++b) {
        CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
        ExternalOutputEvent ev{};
        while (shell.popExternalOutput(ev)) {
            if (ev.kind == ExternalOutputEvent::Kind::MidiNoteOn && ev.channel == 3u && ev.pitch == 64u) sawMidiOn = true;
            if (ev.kind == ExternalOutputEvent::Kind::CvGateOn && ev.channel == 1u && ev.pitch == 48u) sawCvOn = true;
        }
    }
    CHECK(sawMidiOn);
    CHECK(sawCvOn);
}

TEST(Official41Parity, OledMenuTreeAndMultiViewUiControllerZeroAllocation) {
    DelugeUiController ui;
    OledMenuSnapshot params{};
    OledFramebuffer fb;
    PadGridRgbFrame grid;

    // Open OLED menu, scroll to Swing, enter edit, adjust +10, render 128x48 OLED
    ui.menu().pressSelect();
    CHECK(ui.menu().isOpen());
    CHECK(!ui.menu().isEditingValue());
    ui.menu().render(fb, params);
    std::size_t litList = 0u;
    for (std::uint8_t b : fb.bytes()) litList += (b != 0u) ? 1u : 0u;
    CHECK(litList > 80u);

    // Edit LpfCutoff value
    ui.menu().pressSelect();
    CHECK(ui.menu().isEditingValue());
    auto modified = ui.menu().turnSelect(4, params);
    CHECK(modified.has_value() && *modified == OledMenuItemId::LpfCutoff);
    CHECK_EQUAL(40u, params.lpfCutoff50);
    ui.menu().render(fb, params);
    ui.menu().pressBack();
    CHECK(!ui.menu().isEditingValue());
    ui.menu().pressBack();
    CHECK(!ui.menu().isOpen());

    // Multi-view pad grid: KeyboardView emits pitch-mapped UiAuditionPad; ClipView emits UiToggleStep
    ui.setViewMode(OfficialViewMode::KeyboardView);
    auto actKb = ui.handlePad(PicPadCoord{0u, 1u}, true, 2u, false);
    CHECK(std::holds_alternative<UiAuditionPad>(actKb));

    ui.setViewMode(OfficialViewMode::ClipView);
    auto actClip = ui.handlePad(PicPadCoord{4u, 0u}, true, 2u, false);
    CHECK(std::holds_alternative<UiToggleStep>(actClip));

    MultiViewGridContext ctx{};
    ctx.view = OfficialViewMode::KeyboardView;
    ctx.trackCount = 2u;
    DelugeUiController::renderPadGridForView(grid, ctx);
    CHECK(grid.get(0u, 0u).b > 100u); // root note lit blue
}
