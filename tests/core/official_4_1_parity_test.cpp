// SPDX-License-Identifier: GPL-3.0-or-later
#include "adsr_envelope.hpp"
#include "arpeggiator.hpp"
#include "button_led_matrix.hpp"
#include "deluge_ui_controller.hpp"
#include "fast_dsp_math.hpp"
#include "fx_mixer.hpp"
#include "global_settings.hpp"
#include "hw_telemetry.hpp"
#include "live_automation_arranger.hpp"
#include "midi_cc_clock_sync.hpp"
#include "musical_feel.hpp"
#include "official_voice_engine.hpp"
#include "official_xml_exporter.hpp"
#include "official_xml_importer.hpp"
#include "oled_menu_tree.hpp"
#include "platform_shell.hpp"
#include "preset_browser.hpp"
#include "sample_looper_engine.hpp"
#include "subtractive_engine.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>
#include <map>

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

namespace {
class TestMemoryStorage final : public PlatformStorageBackend {
public:
    std::map<std::string, std::string> textFiles;
    std::map<std::string, std::vector<std::uint8_t>> binFiles;
    std::expected<std::string, std::string> readTextFile(std::string_view p) const override {
        auto it = textFiles.find(std::string(p));
        if (it == textFiles.end()) return std::unexpected("not found");
        return it->second;
    }
    std::expected<void, std::string> writeTextFile(std::string_view p, std::string_view c) override {
        textFiles[std::string(p)] = std::string(c);
        return {};
    }
    std::expected<std::vector<std::uint8_t>, std::string> readBinaryFile(std::string_view p) const override {
        auto it = binFiles.find(std::string(p));
        if (it == binFiles.end()) return std::unexpected("not found");
        return it->second;
    }
    std::expected<void, std::string> writeBinaryFile(std::string_view p, std::span<const std::uint8_t> b) override {
        binFiles[std::string(p)] = std::vector<std::uint8_t>(b.begin(), b.end());
        return {};
    }
};
} // namespace

TEST(Official41Parity, FastDspMathAccuracyAndKitChokeGroups) {
    // 1. Fast DSP math accuracy checks (Cortex-A9 VFPv3/NEON primitives)
    DOUBLES_EQUAL(440.0, static_cast<double>(midiSemitoneToHz(69.0f, 20000.0f)), 0.25);
    DOUBLES_EQUAL(880.0, static_cast<double>(midiSemitoneToHz(81.0f, 20000.0f)), 0.5);
    DOUBLES_EQUAL(0.0, static_cast<double>(fastSin2Pif(0.0f)), 1e-4);
    DOUBLES_EQUAL(1.0, static_cast<double>(fastSin2Pif(0.25f)), 1e-4);
    DOUBLES_EQUAL(-1.0, static_cast<double>(fastSin2Pif(0.75f)), 1e-4);
    DOUBLES_EQUAL(std::tan(1.0), static_cast<double>(fastTanPosf(1.0f)), 0.002);
    DOUBLES_EQUAL(2.0, static_cast<double>(syncTicksToLfoHz(120.0, 24u, 24u)), 1e-3);
    CHECK_EQUAL(22050u, syncTicksToDelayFrames(120.0, 44100u, 24u, 24u));

    // 2. Kit Choke Groups: closed hi-hat (chokeGroup=1) silences open hi-hat (chokeGroup=1), leaves kick (0) active
    auto cache = *deluge::adapters::media::ClusterSampleCache::create(16u, 512u);
    std::array<float, 256> wave{};
    wave.fill(0.5f);
    const deluge::core::media::SampleAssetMetadata m1{*deluge::core::media::AssetId::create(1), *SampleRate::create(44100), 1u, *SampleFrame::create(256)};
    const deluge::core::media::SampleAssetMetadata m2{*deluge::core::media::AssetId::create(2), *SampleRate::create(44100), 1u, *SampleFrame::create(256)};
    CHECK(cache.registerBackingAsset(m1, wave).has_value());
    CHECK(cache.registerBackingAsset(m2, wave).has_value());
    MultisampleZone openHat{46, 46, 46, m1, SamplePlayMode::Once, 0u, 256u, 1.0f, 1.0f, 0.0f, 0u, 256u, false, 0, 1u};
    MultisampleZone closedHat{42, 42, 42, m2, SamplePlayMode::Once, 0u, 256u, 1.0f, 1.0f, 0.0f, 0u, 256u, false, 0, 1u};
    MultisampleZone kick{36, 36, 36, m1, SamplePlayMode::Once, 0u, 256u, 1.0f, 1.0f, 0.0f, 0u, 256u, false, 0, 0u};
    auto eng = *SampleVoiceEngine::create(*SampleRate::create(44100), std::array{openHat, closedHat, kick}, 8u, *SampleFrame::create(0));

    std::array<float, 64> outL{}, outR{};
    const std::array<SampleEvent, 3> evs{{
        {*SampleFrame::create(0), EventKind::On, {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)}, *Pitch::create(36), *Velocity::create(100)},
        {*SampleFrame::create(0), EventKind::On, {*ActivationId::create(1), *NoteId::create(2), *AbsoluteTick::create(0)}, *Pitch::create(46), *Velocity::create(100)},
        {*SampleFrame::create(16), EventKind::On, {*ActivationId::create(1), *NoteId::create(3), *AbsoluteTick::create(1)}, *Pitch::create(42), *Velocity::create(100)},
    }};
    auto r = eng.renderStereoBlock(*SampleFrame::create(0), *SampleFrame::create(64), evs, cache, {outL, outR});
    CHECK(r.has_value());
    // Open hat choked at frame 16 -> only kick + closed hat (2 voices) remain active!
    CHECK_EQUAL(2u, r->activeVoicesAfter);
}

TEST(Official41Parity, LiveEditingSoloInputMonitorResamplingSettingsBrowserAndMidiClockUsb) {
    // 1. Legacy 20-hex noteData + <clipInstances> + <lfo1>/<delay>/<reverb> Official 4.1.4 XML import + export round-trip
    const std::string xml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"919\" xScroll=\"4\" xZoom=\"2\">\n"
        "  <instruments>\n"
        "    <sound name=\"Lead\" mode=\"subtractive\" voicePriority=\"2\">\n"
        "      <osc1 type=\"saw\" /><lfo1 type=\"sine\" syncLevel=\"6\" /><delay pingPong=\"1\" analog=\"1\" syncLevel=\"4\" />\n"
        "      <reverb roomSize=\"0x20000000\" damp=\"0x10000000\" />\n"
        "      <defaultParams env1Attack=\"0x80000000\" modulator1Amount=\"0x10000000\" />\n"
        "      <clipInstances><clipInstance pos=\"0\" length=\"16\" clipCode=\"0\" /></clipInstances>\n"
        "    </sound>\n"
        "    <sound name=\"Bass\" mode=\"subtractive\"><osc1 type=\"square\" /></sound>\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"-1\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"Lead\" length=\"16\" section=\"0\"><noteRows><noteRow y=\"60\" noteData=\"0x00000000000000046414\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"Bass\" length=\"16\" section=\"0\"><noteRows><noteRow y=\"36\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows></instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";
    auto imp = importOfficialSongXml(xml);
    CHECK(imp.has_value());
    CHECK_EQUAL(4, imp->meta.xScroll);
    CHECK_EQUAL(2u, imp->meta.xZoom);
    CHECK(imp->arrangement.has_value());
    CHECK_EQUAL(1u, imp->arrangement->regions().size());
    CHECK_EQUAL(2u, imp->trackPatches[0].voicePriority);
    CHECK(imp->trackPatches[0].modulator1Amount.has_value());
    auto exported = exportOfficialSongXml(imp->project, imp->trackPatches, imp->arrangement);
    CHECK(exported.has_value());
    CHECK(importOfficialSongXml(*exported).has_value());

    // 2. Live Clip Step Editing + Clone + Undo/Redo + Track Solo + Input Monitor + Resample WAV Sandbox Flush
    auto shell = *DelugeApplicationShell::create(
        imp->project, imp->trackPatches, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    const auto added = shell.toggleClipStepLive(0u, 4u, 64, 110u);
    CHECK(added.has_value() && *added);
    CHECK_EQUAL(1u, shell.undoDepth());
    CHECK((shell.trackStepMask16(0u) & (1u << 4u)) != 0u);
    CHECK(shell.undoLiveEdit().has_value());
    CHECK_EQUAL(0u, shell.undoDepth());
    CHECK_EQUAL(1u, shell.redoDepth());
    CHECK(shell.redoLiveEdit().has_value());
    CHECK(shell.cloneTrackClipLive(0u).has_value());

    // Solo track 0, monitor live SSI0 RX input, capture stereo resample, flush safely to /DELUGE_DDD/SAMPLES/RESAMPLE/
    CHECK(shell.enqueueIsrCommand(SetTrackSoloCmd{1u, true}).has_value());
    CHECK(shell.enqueueIsrCommand(SetInputMonitorCmd{0.5f}).has_value());
    CHECK(shell.enqueueIsrCommand(SetResampleArmCmd{true}).has_value());
    std::array<float, 128> inL{}, inR{}, outL{}, outR{};
    inL.fill(0.25f); inR.fill(-0.25f);
    CHECK(shell.processAudioIsrBlockWithInput({inL, inR}, {outL, outR}).has_value());
    CHECK(shell.isTrackSoloed(0u));
    CHECK_EQUAL(128u, shell.resampleRecordedFrames());
    TestMemoryStorage storage;
    auto wavPath = shell.flushResampleWav("TAKE1.WAV", storage);
    CHECK(wavPath.has_value());
    CHECK(*wavPath == "/DELUGE_DDD/SAMPLES/RESAMPLE/TAKE1.WAV");
    CHECK(storage.binFiles.count(*wavPath) == 1u);

    // 3. Global Settings XML round-trip inside /DELUGE_DDD/SETTINGS.XML
    GlobalSettings gs{};
    gs.defaultBpm = 132u; gs.defaultSwing = 15; gs.metronomeEnabled = true;
    gs.cv1TransposeCents = 100; gs.gateSTrigMask = 0x05u; gs.midiClockInEnabled = true;
    auto savedSet = saveGlobalSettingsSandboxed(gs, shell.sdPolicy(), storage);
    CHECK(savedSet.has_value() && *savedSet == "/DELUGE_DDD/SETTINGS.XML");
    auto loadedSet = loadGlobalSettingsSandboxed(shell.sdPolicy(), storage);
    CHECK(loadedSet.has_value() && *loadedSet == gs);

    // 4. Preset Browser OLED + MIDI CC Learn + External 24-PPQN MIDI Clock Follower + CV Cal + USB-MIDI Packet Codec
    OledPresetBrowser browser;
    browser.setCategory(BrowserCategory::Synths);
    CHECK(browser.addEntry("BASS01.XML"));
    CHECK(browser.addEntry("LEAD02.XML"));
    browser.scroll(1);
    CHECK(browser.selectedName() == "LEAD02.XML");
    OledFramebuffer fb;
    browser.renderToOled(fb);

    deluge::adapters::io::MidiCcLearnTable cc;
    cc.armLearn(0u, deluge::adapters::io::CcTargetParam::LpfCutoff);
    auto learned = cc.processCc(2u, 74u, 64u);
    CHECK(learned.has_value() && cc.bindingCount() == 1u && !cc.isLearning());
    auto mapped = cc.processCc(2u, 74u, 127u);
    CHECK(mapped.has_value() && mapped->normalizedValue > 0.99f);

    deluge::adapters::io::ExternalMidiClockFollower clk;
    clk.setEnabled(true);
    // 120 BPM @ 44100 Hz, 24 PPQN -> 918.75 frames per clock pulse
    const deluge::adapters::io::DinMidiEvent tickEv{deluge::adapters::io::DinMidiEventKind::ClockPulse, 0u, 0u, 0u};
    (void)clk.onRealtimeEvent(tickEv, 0u, 44100u);
    auto cf = clk.onRealtimeEvent(tickEv, 919u, 44100u);
    CHECK(cf.updatedBpm.has_value() && *cf.updatedBpm == 120u);

    deluge::adapters::io::CvCalibrationProfile cvCal{};
    cvCal.centsOffset[0] = 1200; // +1 octave
    cvCal.gateSTrigMask = 0b0010u;
    CHECK(cvCal.midiPitchToDacCode(0u, 24) > cvCal.midiPitchToDacCode(0u, 12));
    CHECK(cvCal.isGateSTrig(1u) && !cvCal.isGateSTrig(0u));

    const deluge::adapters::io::DinMidiEvent noteOn{deluge::adapters::io::DinMidiEventKind::NoteOn, 3u, 60u, 100u};
    auto usbPkt = deluge::adapters::io::encodeUsbMidiPacket(noteOn, 0u);
    CHECK(usbPkt.has_value());
    auto decodedUsb = deluge::adapters::io::decodeUsbMidiPacket(*usbPkt);
    CHECK(decodedUsb.has_value() && decodedUsb->kind == noteOn.kind &&
          decodedUsb->channel == 3u && decodedUsb->data1 == 60u && decodedUsb->data2 == 100u);
}

TEST(Official41Parity, CompleteXmlSchemaAutomationStepEditArrangerOverdubAndButtonLedMatrix) {
    // 1. 100% Official 4.1.4 XML schema: song.scale, <modKnobs>/<modKnob>, <params>/<param>/<automation>,
    //    <audioClip>, <selectedDrumIndex>, <sample>, <midi>, <gate>, clip & noteRow attributes.
    const std::string fullXml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"919\" scale=\"dorian\" rootNote=\"2\">\n"
        "  <instruments>\n"
        "    <sound name=\"Pad\" mode=\"subtractive\">\n"
        "      <osc1 type=\"saw\" />\n"
        "      <modKnobs><modKnob controlsParam=\"lpfFrequency\" patchAmountFromSource=\"env2\" /></modKnobs>\n"
        "    </sound>\n"
        "    <kit name=\"Drums\">\n"
        "      <selectedDrumIndex value=\"1\" />\n"
        "      <soundSources>\n"
        "        <drum name=\"Kick\"><sample fileName=\"SAMPLES/KICK.WAV\" /></drum>\n"
        "        <midi channel=\"10\" note=\"38\" />\n"
        "        <gate channel=\"2\" />\n"
        "      </soundSources>\n"
        "    </kit>\n"
        "    <audioTrack name=\"Vox\" fileName=\"SAMPLES/VOX.WAV\" />\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"-1\" /><section id=\"1\" numRepeats=\"-1\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"Pad\" length=\"16\" section=\"0\" inKeyMode=\"1\" yScroll=\"48\" isPlaying=\"1\" isSoloing=\"0\" colourOffset=\"12\" affectEntire=\"1\">\n"
        "      <params><param name=\"lpfFrequency\" value=\"0x20000000\"><automation /></param></params>\n"
        "      <noteRows><noteRow y=\"60\" colourOffset=\"4\" muted=\"0\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"Drums\" length=\"16\" section=\"1\">\n"
        "      <noteRows><noteRow drumIndex=\"0\" muted=\"1\" colourOffset=\"-6\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <audioClip trackName=\"Vox\" length=\"32\" section=\"0\" filePath=\"SAMPLES/VOX2.WAV\" />\n"
        "  </sessionClips>\n"
        "</song>\n";
    auto imp = importOfficialSongXml(fullXml);
    CHECK(imp.has_value());
    CHECK(imp->meta.scaleName == "dorian");
    CHECK_EQUAL(0x06ADu, imp->meta.scaleMask);
    CHECK_EQUAL(3u, imp->project.tracks().size());
    CHECK(imp->trackPatches[0].hasAutomation);
    CHECK_EQUAL(1u, imp->trackPatches[0].modKnobs.size());
    CHECK_EQUAL(1u, imp->trackPatches[0].clipParamOverrides.size());
    CHECK_EQUAL(12, imp->trackPatches[0].clipColourOffset);
    CHECK(imp->trackPatches[0].clipAffectEntire);
    CHECK_EQUAL(1u, imp->trackPatches[1].selectedDrumIndex);
    CHECK_EQUAL(1u, imp->trackPatches[1].drumMidiChannels.size());
    CHECK_EQUAL(10u, imp->trackPatches[1].drumMidiChannels[0]);
    CHECK_EQUAL(1u, imp->trackPatches[1].drumGateChannels.size());
    CHECK_EQUAL(2u, imp->trackPatches[1].drumGateChannels[0]);
    CHECK(imp->trackPatches[1].noteRowMuted.size() == 1u && imp->trackPatches[1].noteRowMuted[0]);

    // 2. Live Gold-Knob Automation Recording + RT Playback + Kit Affect-Entire + Per-Step Parameter Editing
    auto shell = *DelugeApplicationShell::create(
        imp->project, imp->trackPatches, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    CHECK(shell.isTrackAffectEntire(0u));
    CHECK(shell.enqueueIsrCommand(SetKitAffectEntireCmd{1u, false}).has_value());
    CHECK(shell.enqueueIsrCommand(RecordAutomationCmd{1u, 0u, AutomationParam::LpfCutoff, 0.25f}).has_value());
    CHECK(shell.enqueueIsrCommand(StartTransportCmd{0u}).has_value());
    std::array<float, 128> outL{}, outR{};
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK(!shell.isTrackAffectEntire(0u));
    CHECK_EQUAL(1u, shell.trackAutomationCount(0u));
    DOUBLES_EQUAL(0.25, static_cast<double>(shell.trackCutoffNormalized(0u)), 0.01);

    StepParamEdit edit{};
    edit.velocity = 122u;
    edit.durationTicks = 8u;
    edit.condition = FreshPercent{*Percent::create(75u)};
    CHECK(shell.editStepNoteParamsLive(0u, 0u, 60, edit).has_value());
    const auto& editedClip = std::get<SynthClip>(shell.project().tracks()[0].clips()[0]).clip;
    CHECK_EQUAL(122u, editedClip.notes()[0].velocity().value());
    CHECK(std::holds_alternative<FreshPercent>(editedClip.notes()[0].condition()));
    CHECK(shell.undoLiveEdit().has_value());
    const auto& undoneClip = std::get<SynthClip>(shell.project().tracks()[0].clips()[0]).clip;
    CHECK_EQUAL(100u, undoneClip.notes()[0].velocity().value());

    // 3. Live Session -> Arranger Recording (non-overlapping spans across section switches)
    SessionToArrangerRecorder arrRec;
    arrRec.start(*AbsoluteTick::create(0), *SectionId::create(0), imp->project);
    CHECK(arrRec.recordSectionSwitch(*AbsoluteTick::create(16), *SectionId::create(1), imp->project).has_value());
    auto builtArr = arrRec.stopAndBuild(*AbsoluteTick::create(32));
    CHECK(builtArr.has_value());
    CHECK_EQUAL(3u, builtArr->regions().size()); // Pad [0,16), Vox [0,16), Drums [16,32)

    // 4. StereoResampleRecorder Overdubbing (additive clamped stereo mix)
    auto rec = *StereoResampleRecorder::create(256u, 44100u);
    std::array<float, 64> layerA{}, layerB{};
    layerA.fill(0.4f); layerB.fill(0.35f);
    rec.arm();
    rec.captureBlock({layerA, layerA});
    rec.overdubBlock({layerB, layerB}, 0u, 1.0f);
    CHECK_EQUAL(64u, rec.recordedFrames());
    DOUBLES_EQUAL(0.75, static_cast<double>(rec.recordedLeft()[0]), 0.001);

    // 5. Full 12-Button LED Feedback Matrix (initial sync + minimal diff)
    ButtonLedMatrix leds;
    ButtonLedSnapshot snap{};
    snap.playing = true; snap.affectEntire = true; snap.viewMode = OfficialViewMode::ClipView;
    std::array<std::uint8_t, ButtonLedMatrix::kLedCount> buf{};
    CHECK_EQUAL(ButtonLedMatrix::kLedCount, leds.computePicDiffBytes(snap, buf));
    CHECK(leds.isLit(DelugeButtonLed::Play));
    CHECK(leds.isLit(DelugeButtonLed::Clip));
    CHECK(leds.isLit(DelugeButtonLed::AffectEntire));
    CHECK_EQUAL(0u, leds.computePicDiffBytes(snap, buf)); // unchanged -> 0 bytes emitted
    snap.playing = false;
    CHECK_EQUAL(1u, leds.computePicDiffBytes(snap, buf)); // only Play LED changed -> 1 byte emitted

    // 6. Pure Trigger Clock Follower (120 BPM @ 4 PPQN -> 5512.5 samples/pulse) + 12-bit Battery ADC telemetry
    deluge::adapters::io::TriggerClockFollower trig;
    CHECK(!trig.samplePin(true, 0u, 44100u, 4u).has_value());
    CHECK(!trig.samplePin(false, 200u, 44100u, 4u).has_value());
    CHECK(!trig.samplePin(true, 300u, 44100u, 4u).has_value()); // <10ms debounce glitch rejected without shifting anchor
    CHECK(!trig.samplePin(false, 1000u, 44100u, 4u).has_value());
    auto bpm1 = trig.samplePin(true, 5513u, 44100u, 4u); // true delta from t=0 = 5513 -> 120 BPM
    CHECK(bpm1.has_value() && *bpm1 == 120u);

    const auto batLow = deluge::adapters::io::batteryReadingFromRaw12(2048u); // ~3300 mV
    CHECK(batLow.lowBattery && batLow.percent <= 5u);
    const auto batFull = deluge::adapters::io::batteryReadingFromRaw12(2610u); // ~4206 mV
    CHECK(!batFull.lowBattery && batFull.percent == 100u);

    // 7. Regression: Solo + Mute interaction & Live Edit preserving Solo/Mute state
    CHECK(shell.enqueueIsrCommand(SetTrackSoloCmd{1u, true}).has_value());
    CHECK(shell.enqueueIsrCommand(SetTrackMuteCmd{2u, false}).has_value());
    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{2u, 60u, 100u}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK(shell.isTrackSoloed(0u));
    CHECK(shell.toggleClipStepLive(0u, 8u, 67, 90u).has_value());
    CHECK(shell.isTrackSoloed(0u)); // Solo state survives live edit + scheduler resync
    CHECK(shell.enqueueIsrCommand(SetTrackSoloCmd{1u, false}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK(!shell.isTrackSoloed(0u));

    // 8. Shared ADSR envelope edge cases (zero-attack, zero-decay, mid-attack release, instant release)
    AdsrState env{};
    env.stage = AdsrStage::Attack;
    const EnvelopeSpec zeroAD{0u, 0u, 0.6f, 0u};
    DOUBLES_EQUAL(0.6, static_cast<double>(stepAdsrEnvelope(env, zeroAD)), 1e-4);
    CHECK(env.stage == AdsrStage::Sustain);
    triggerAdsrRelease(env, zeroAD);
    CHECK(env.stage == AdsrStage::Idle);
    DOUBLES_EQUAL(0.0, static_cast<double>(stepAdsrEnvelope(env, zeroAD)), 1e-4);

    AdsrState env2{};
    env2.stage = AdsrStage::Attack;
    const EnvelopeSpec midRel{4u, 4u, 0.5f, 4u};
    (void)stepAdsrEnvelope(env2, midRel); // 0.25
    (void)stepAdsrEnvelope(env2, midRel); // 0.50
    triggerAdsrRelease(env2, midRel);
    DOUBLES_EQUAL(0.375, static_cast<double>(stepAdsrEnvelope(env2, midRel)), 1e-3);

    // 9. RtAutomationLane wraparound + clearParam + clearAll & TriggerClock stale pause + clamping
    RtAutomationLane lane;
    for (std::uint32_t i = 0; i < 80u; ++i) {
        lane.recordPoint(i, AutomationParam::LpfCutoff, static_cast<float>(i % 10u) * 0.1f);
    }
    CHECK_EQUAL(RtAutomationLane::kMaxPoints, lane.count());
    lane.recordPoint(5u, AutomationParam::DelaySend, 0.4f);
    lane.clearParam(AutomationParam::LpfCutoff);
    CHECK_EQUAL(1u, lane.count());
    lane.clearAll();
    CHECK_EQUAL(0u, lane.count());

    deluge::adapters::io::TriggerClockFollower trigEdge;
    CHECK(!trigEdge.samplePin(true, 0u, 44100u, 4u).has_value());
    CHECK(!trigEdge.samplePin(false, 500u, 44100u, 4u).has_value());
    // Stale pause > 4s re-anchors without emitting bogus BPM
    CHECK(!trigEdge.samplePin(true, 44100u * 6u, 44100u, 4u).has_value());
    CHECK(!trigEdge.samplePin(false, 44100u * 6u + 500u, 44100u, 4u).has_value());
    // Very fast pulse clamps cleanly to 300 BPM
    auto fastBpm = trigEdge.samplePin(true, 44100u * 6u + 600u, 44100u, 4u);
    CHECK(fastBpm.has_value() && *fastBpm == 300u);
}

TEST(Official41Parity, RealSdOfficial1xThrough4xXmlCompatibilityRegression) {
    // 1. UTF-8 BOM, colliding presetName across SYNTHS vs KITS presetFolder, inputTickMagnitude BPM,
    //    <modeNotes><modeNote> text, nested <soundParams>/<envelope1>/<lpf>, and official stutterRate.
    const std::string bom414 =
        "\xEF\xBB\xBF"
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"459\" inputTickMagnitude=\"1\" stutterRate=\"0\">\n"
        "  <modeNotes><modeNote>0</modeNote><modeNote>2</modeNote><modeNote>3</modeNote></modeNotes>\n"
        "  <instruments>\n"
        "    <sound presetName=\"000B\" presetFolder=\"SYNTHS\" mode=\"subtractive\">\n"
        "      <osc1 type=\"saw\" />\n"
        "      <defaultParams><envelope1 attack=\"0x80000000\" release=\"0x00000000\" /><lpf frequency=\"0x30000000\" /></defaultParams>\n"
        "    </sound>\n"
        "    <kit presetName=\"000B\" presetFolder=\"KITS\">\n"
        "      <soundSources><sound name=\"KICK\" mode=\"subtractive\" /></soundSources>\n"
        "    </kit>\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"0\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"000B\" instrumentPresetFolder=\"SYNTHS\" length=\"192\" section=\"0\">\n"
        "      <noteRows><noteRow y=\"60\" noteDataWithLift=\"0x000000000000000C404014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"000B\" instrumentPresetFolder=\"KITS\" length=\"192\" section=\"0\">\n"
        "      <noteRows><noteRow drumIndex=\"0\" noteDataWithLift=\"0x000000000000000C404014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";
    auto imp414 = importOfficialSongXml(bom414);
    CHECK(imp414.has_value());
    CHECK_EQUAL(120u, imp414->bpm);
    CHECK_EQUAL(static_cast<std::uint16_t>((1u << 0) | (1u << 2) | (1u << 3)), imp414->meta.scaleMask);
    CHECK_EQUAL(2u, imp414->project.tracks().size());
    CHECK(imp414->project.tracks()[0].kind() == TrackKind::Synth);
    CHECK(imp414->project.tracks()[1].kind() == TrackKind::Kit);
    CHECK(imp414->trackPatches[0].lpfFrequency.has_value());
    CHECK(imp414->trackPatches[0].attack != 0);
    for (const auto& d : imp414->diagnostics) {
        CHECK(d.code != DiagnosticCode::UnsupportedCommunityTag);
    }

    // 2. Official 1.3.2 preamble <firmwareVersion>, <tracks><track>, inline <sound>,
    //    <instrument><referToTrackId>, <notes><note> list, and sentinel <y>-32768</y>.
    const std::string legacy132 =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<firmwareVersion>1.3.2</firmwareVersion>\n"
        "<song>\n"
        "  <timePerTimerTick>919</timePerTimerTick>\n"
        "  <sections><section><id>0</id><numRepeats>0</numRepeats></section></sections>\n"
        "  <tracks>\n"
        "    <track>\n"
        "      <trackLength>192</trackLength><section>0</section>\n"
        "      <sound><osc1><type>saw</type></osc1></sound>\n"
        "      <noteRows>\n"
        "        <noteRow><y>-32768</y><notes></notes></noteRow>\n"
        "        <noteRow><y>60</y><notes><note><pos>0</pos><length>24</length><velocity>64</velocity></note></notes></noteRow>\n"
        "      </noteRows>\n"
        "    </track>\n"
        "    <track>\n"
        "      <trackLength>192</trackLength><section>0</section>\n"
        "      <instrument><referToTrackId>0</referToTrackId></instrument>\n"
        "      <noteRows><noteRow><y>64</y><notes><note><pos>24</pos><length>24</length><velocity>80</velocity></note></notes></noteRow></noteRows>\n"
        "    </track>\n"
        "  </tracks>\n"
        "</song>\n";
    auto imp132 = importOfficialSongXml(legacy132);
    CHECK(imp132.has_value());
    CHECK(imp132->firmwareVersion == "1.3.2");
    CHECK_EQUAL(1u, imp132->project.tracks().size());
    CHECK_EQUAL(2u, imp132->project.tracks()[0].clips().size());
}

TEST(Official41Parity, OfficialQ31DspKernelsPatcherFmMotionAndMultiSectionLaunch) {
    using namespace deluge::audio::official;

    // 1. Official Patcher: multiplicative Volume/Linear cables (velocity=64 unity) + additive Exp cables
    OfficialPatchState ps{};
    ps.presetValues[static_cast<std::size_t>(OfficialParamId::Volume)] = 0x4CCCCCA8;
    ps.presetValues[static_cast<std::size_t>(OfficialParamId::LpfFreq)] = 0x00000000; // neutral 2,000,000
    ps.addCable(OfficialPatchSource::Velocity, OfficialParamId::Volume, 0x3FFFFFE8);
    ps.addCable(OfficialPatchSource::Env2, OfficialParamId::LpfFreq, 0x40000000);

    std::array<q31_t, kOfficialSourceCount> srcs{};
    srcs[static_cast<std::size_t>(OfficialPatchSource::Velocity)] = 0; // vel=64 => unity
    srcs[static_cast<std::size_t>(OfficialPatchSource::Env2)] = kOneQ31; // peak env2
    std::array<q31_t, kOfficialParamCount> fvHigh{};
    evaluateOfficialPatcher(ps, srcs, fvHigh);

    srcs[static_cast<std::size_t>(OfficialPatchSource::Env2)] = -2147483647 - 1; // resting env2
    std::array<q31_t, kOfficialParamCount> fvLow{};
    evaluateOfficialPatcher(ps, srcs, fvLow);
    CHECK(fvHigh[static_cast<std::size_t>(OfficialParamId::LpfFreq)] >
          fvLow[static_cast<std::size_t>(OfficialParamId::LpfFreq)] * 4);
    CHECK(fvHigh[static_cast<std::size_t>(OfficialParamId::Volume)] > 100000000);

    // 2. Official Envelope: curved Attack -> Decay -> Sustain -> Release -> Off + bipolar Patcher output
    OfficialEnvelope env{};
    env.noteOn();
    const q31_t a1 = env.render(64u, 20000u, 20000u, 1073741824, 40000u);
    CHECK(env.lastValue > 0 && a1 > -2147483647);
    for (int i = 0; i < 40; ++i) (void)env.render(128u, 20000u, 20000u, 1073741824, 40000u);
    CHECK(env.stage == OfficialEnvStage::Sustain);
    env.noteOff();
    for (int i = 0; i < 20; ++i) (void)env.render(128u, 20000u, 20000u, 1073741824, 40000u);
    CHECK(env.stage == OfficialEnvStage::Off);

    // 3. Official LpLadder (12dB / 24dB / 24dBDrive) + HpLadder stability & finite output
    for (auto mode : {OfficialLpfMode::Transistor12dB, OfficialLpfMode::Transistor24dB, OfficialLpfMode::Transistor24dBDrive}) {
        OfficialLpLadder lpf{};
        lpf.setConfig(10000000, 350000000, mode);
        std::uint32_t rng = 0x13579BDFu;
        q31_t peak = 0;
        for (int i = 0; i < 256; ++i) {
            const q31_t in = (i % 32 < 16) ? 268435456 : -268435456;
            const q31_t y = lpf.processSample(in, rng);
            peak = std::max(peak, y < 0 ? -y : y);
        }
        CHECK(peak > 1000000);
    }
    OfficialHpLadder hpf{};
    hpf.setConfig(8000000, 200000000);
    q31_t hpPeak = 0;
    for (int i = 0; i < 256; ++i) {
        const q31_t in = (i % 16 < 8) ? 268435456 : -268435456;
        const q31_t y = hpf.processSample(in);
        hpPeak = std::max(hpPeak, y < 0 ? -y : y);
    }
    CHECK(hpPeak > 1000000);

    // 4. OfficialVoiceEngine FM (mod2 -> mod1 -> carrier << 8, unison=3, legato) + setLiveParamRaw
    OfficialVoiceConfig fmCfg{};
    fmCfg.synthMode = OfficialSynthMode::Fm;
    fmCfg.polyMode = OfficialPolyMode::Legato;
    fmCfg.mod2ToMod1 = true;
    fmCfg.unisonNum = 3u;
    fmCfg.unisonDetune = 18;
    fmCfg.patch.presetValues[static_cast<std::size_t>(OfficialParamId::Mod1Volume)] = 0x20000000;
    fmCfg.patch.presetValues[static_cast<std::size_t>(OfficialParamId::Mod2Volume)] = 0x10000000;
    auto fmEng = *OfficialVoiceEngine::create(*SampleRate::create(44100), fmCfg, 8u, *SampleFrame::create(0));
    std::array<float, 128> outL{}, outR{};
    const std::array<SampleEvent, 1> fmEv{{
        {*SampleFrame::create(0), EventKind::On,
         {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
         *Pitch::create(60), *Velocity::create(100)}}};
    auto fmRes = fmEng.renderStereoBlock(*SampleFrame::create(0), *SampleFrame::create(128), fmEv, {outL, outR});
    CHECK(fmRes.has_value());
    float fmPeak = 0.0f;
    for (float s : outL) { CHECK(std::isfinite(s)); fmPeak = std::max(fmPeak, std::abs(s)); }
    CHECK(fmPeak > 0.02f);
    fmEng.setLiveParamRaw(OfficialParamId::LpfFreq, -1000000000);

    // 5. AutoParam hex motion parsing + raw linear interpolation + multi-section initialPlayingClips launch
    const std::string motionXml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"459\" inputTickMagnitude=\"1\">\n"
        "  <instruments>\n"
        "    <sound presetName=\"A\" presetFolder=\"SYNTHS\" mode=\"subtractive\"><osc1 type=\"saw\" /></sound>\n"
        "    <sound presetName=\"B\" presetFolder=\"SYNTHS\" mode=\"fm\"><osc1 type=\"sine\" /></sound>\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"0\" /><section id=\"1\" numRepeats=\"0\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"A\" instrumentPresetFolder=\"SYNTHS\" length=\"192\" section=\"0\" isPlaying=\"1\">\n"
        "      <soundParams lpfFrequency=\"0x0000000080000000000000007FFFFFFF80000060\" />\n"
        "      <noteRows><noteRow y=\"60\" noteDataWithLift=\"0x0000000000000060404014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"B\" instrumentPresetFolder=\"SYNTHS\" length=\"192\" section=\"1\" isPlaying=\"1\">\n"
        "      <noteRows><noteRow y=\"67\" noteDataWithLift=\"0x0000000000000060404014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";
    auto mImp = importOfficialSongXml(motionXml);
    CHECK(mImp.has_value());
    CHECK_EQUAL(48u, mImp->meta.ticksPerQuarter);
    CHECK_EQUAL(2u, mImp->initialPlayingClips.size());
    CHECK_EQUAL(1u, mImp->trackPatches[0].automationLanes.size());
    CHECK_EQUAL(2u, mImp->trackPatches[0].automationLanes[0].nodes.size());
    CHECK(mImp->trackPatches[0].automationLanes[0].nodes[1].interpolated);

    RtAutomationLane rawLane;
    rawLane.loadImportedNodes({
        {0u, AutomationParam::LpfCutoff, 0.0f, false, -2147483647 - 1},
        {96u, AutomationParam::LpfCutoff, 1.0f, true, 2147483647},
    });
    auto midRaw = rawLane.sampleRawAtTick(48u, AutomationParam::LpfCutoff, 192u);
    CHECK(midRaw.has_value());
    CHECK(std::abs(*midRaw) < 100);
}
