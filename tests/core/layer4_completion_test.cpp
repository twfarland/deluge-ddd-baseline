// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_storage.hpp"
#include "oled_framebuffer.hpp"
#include "pad_grid_renderer.hpp"
#include "din_midi_stream.hpp"
#include "platform_shell.hpp"
#include "sd_safety.hpp"
#include "wav_codec.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::persistence;
using namespace deluge::adapters::platform;

namespace {

class MemoryStorage final : public PlatformStorageBackend {
public:
    std::map<std::string, std::string> files;
    std::vector<std::string> writeLog;

    std::expected<std::string, std::string> readTextFile(std::string_view normalizedPath) const override {
        auto it = files.find(std::string(normalizedPath));
        if (it == files.end()) return std::unexpected("not found");
        return it->second;
    }

    std::expected<void, std::string> writeTextFile(std::string_view normalizedPath, std::string_view content) override {
        std::string key(normalizedPath);
        writeLog.push_back(key);
        files[std::move(key)] = std::string(content);
        return {};
    }
};

Project makeTwoSectionProject() {
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(4), *Pitch::create(64),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1, n2});

    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(0), *Pitch::create(67),
        *Velocity::create(105), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(8), std::array{n3});

    const auto n4 = *Note::create(
        *NoteId::create(4), *TickPosition::create(0), *Pitch::create(48),
        *Velocity::create(115), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto c3 = *Clip::create(*ClipId::create(3), *TickDuration::create(8), std::array{n4});

    const auto tr1 = *Track::create(
        *TrackId::create(1), TrackKind::Synth,
        std::array<ClipDefinition, 2>{SynthClip{c1}, SynthClip{c2}});
    const auto tr2 = *Track::create(
        *TrackId::create(2), TrackKind::Synth,
        std::array<ClipDefinition, 1>{SynthClip{c3}});

    const auto sec0 = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1), *ClipId::create(3)});
    const auto sec1 = *Section::create(*SectionId::create(1), 1, std::array{*ClipId::create(2), *ClipId::create(3)});
    return *Project::create(std::array{tr1, tr2}, std::array{sec0, sec1});
}

} // namespace

TEST_GROUP(Layer4PlatformAndSafety) {};

TEST(Layer4PlatformAndSafety, SdPathPolicyProtectsUserFoldersAndRedirectsSavesIntoSandbox) {
    const auto policy = *SdPathPolicy::create();

    // Reads permitted across original user folders; slash normalization preserves FAT32 LFN case.
    auto r1 = policy.validateRead("songs\\SONG001.xml");
    CHECK(r1.has_value());
    CHECK(*r1 == "/songs/SONG001.xml");

    auto r2 = policy.validateRead("/SAMPLES/KITS/KICK.WAV");
    CHECK(r2.has_value());
    CHECK(*r2 == "/SAMPLES/KITS/KICK.WAV");

    auto r3 = policy.validateRead("/deluge_ddd/songs/copy.xml");
    CHECK(r3.has_value());
    CHECK(*r3 == "/deluge_ddd/songs/copy.xml");

    // Writes strictly forbidden outside /DELUGE_DDD/ (case-insensitive check).
    CHECK(!policy.validateWrite("/SONGS/SONG001.XML").has_value());
    CHECK(!policy.validateWrite("/SoNgS/song001.xml").has_value());
    CHECK(!policy.validateWrite("/SYNTHS/SYNT001.XML").has_value());
    CHECK(!policy.validateWrite("/KITS/KIT001.XML").has_value());
    CHECK(!policy.validateWrite("/SAMPLES/KICK.WAV").has_value());
    CHECK(!policy.validateWrite("/DELUGE.BIN").has_value());
    CHECK(!policy.validateWrite("/DELUGE_DDD_FAKE/SONG.XML").has_value());
    CHECK(!policy.validateWrite("/").has_value());

    // Writes strictly permitted inside /DELUGE_DDD/ (case-insensitive prefix match, LFN case preserved).
    auto w1 = policy.validateWrite("/DeLuGe_DdD/songs/song001.xml");
    CHECK(w1.has_value());
    CHECK(*w1 == "/DeLuGe_DdD/songs/song001.xml");

    // Deletes strictly forbidden outside /DELUGE_DDD/ and for /DELUGE_DDD root itself.
    CHECK(!policy.validateDelete("/SONGS/SONG001.XML").has_value());
    CHECK(!policy.validateDelete("/DELUGE_DDD").has_value());
    auto d1 = policy.validateDelete("/DELUGE_DDD/SONGS/OLD.XML");
    CHECK(d1.has_value());

    // Traversal, empty, and illegal FAT32 characters rejected.
    CHECK(!policy.validateRead("").has_value());
    CHECK(!policy.validateRead("/DELUGE_DDD/../SONGS/SONG001.XML").has_value());
    CHECK(!policy.validateWrite("/DELUGE_DDD/../DELUGE.BIN").has_value());
    CHECK(!policy.validateWrite("/DELUGE_DDD/BAD*NAME.XML").has_value());
    CHECK(!policy.validateRead("/SONGS/BAD?NAME.XML").has_value());

    // Copy-on-write save redirect maps user paths into /DELUGE_DDD/... idempotently.
    auto cow1 = policy.redirectSavePath("/SONGS/SONG001.XML");
    CHECK(cow1.has_value());
    CHECK(*cow1 == "/DELUGE_DDD/SONGS/SONG001.XML");

    auto cow2 = policy.redirectSavePath(*cow1);
    CHECK(cow2.has_value());
    CHECK(*cow2 == "/DELUGE_DDD/SONGS/SONG001.XML");

    // Prefix spoof path gets cleanly redirected inside sandbox rather than bypassed.
    auto cow3 = policy.redirectSavePath("/DELUGE_DDD_EXTRA/FOO.XML");
    CHECK(cow3.has_value());
    CHECK(*cow3 == "/DELUGE_DDD/DELUGE_DDD_EXTRA/FOO.XML");
}

TEST(Layer4PlatformAndSafety, SpscRingPreservesFifoWraparoundAndBoundedCapacity) {
    SpscRing<std::uint32_t, 8> ring;
    std::uint32_t out = 0;
    CHECK(!ring.pop(out));

    // CapacityPow2 == 8 holds 7 items before full.
    for (std::uint32_t i = 1; i <= 7; ++i) {
        CHECK(ring.push(i));
    }
    CHECK(!ring.push(99));
    CHECK_EQUAL(7u, ring.approxSize());

    for (std::uint32_t i = 1; i <= 7; ++i) {
        CHECK(ring.pop(out));
        CHECK_EQUAL(i, out);
    }
    CHECK(!ring.pop(out));

    // Wraparound stress across 200 items.
    for (std::uint32_t i = 100; i < 300; ++i) {
        CHECK(ring.push(i));
        CHECK(ring.pop(out));
        CHECK_EQUAL(i, out);
    }
    CHECK_EQUAL(0u, ring.approxSize());
}

TEST(Layer4PlatformAndSafety, ApplicationShellSandboxedSavePreservesOriginalUserFiles) {
    const auto proj = makeTwoSectionProject();
    auto shell = *DelugeApplicationShell::create(
        proj, {}, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));

    MemoryStorage storage;
    const std::string originalUserContent = "<song firmwareVersion=\"4.1.4\"><sentinel>ORIGINAL_UNTOUCHED</sentinel></song>";
    storage.files["/SONGS/USER001.XML"] = originalUserContent;

    // Save requested at user path MUST redirect into /DELUGE_DDD/SONGS/USER001.XML.
    auto savedPath = shell.saveSongSandboxed("/SONGS/USER001.XML", storage);
    CHECK(savedPath.has_value());
    CHECK(*savedPath == "/DELUGE_DDD/SONGS/USER001.XML");

    // Original user file is byte-for-byte untouched!
    CHECK(storage.files["/SONGS/USER001.XML"] == originalUserContent);
    CHECK_EQUAL(1u, storage.writeLog.size());
    CHECK(storage.writeLog[0] == "/DELUGE_DDD/SONGS/USER001.XML");

    // Reloading the sandboxed XML round-trips through OfficialXmlPersistence.
    auto reloaded = shell.loadSongReadOnly("/DELUGE_DDD/SONGS/USER001.XML", storage);
    CHECK(reloaded.has_value());
    CHECK_EQUAL(2u, reloaded->project.tracks().size());
    CHECK_EQUAL(2u, reloaded->project.sections().size());
}

TEST(Layer4PlatformAndSafety, ApplicationShellProcessesSpscCommandsAndRendersBoundedStereoAudio) {
    const auto proj = makeTwoSectionProject();
    auto shell = *DelugeApplicationShell::create(
        proj, {}, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));

    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outL{};
    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outR{};
    double energy = 0.0;

    for (std::size_t blk = 0; blk < 64; ++blk) {
        if (blk == 12) {
            CHECK(shell.enqueueIsrCommand(LaunchSectionCmd{1u, 16u}).has_value());
        }
        if (blk == 20) {
            CHECK(shell.enqueueIsrCommand(SetTrackMuteCmd{1u, true}).has_value());
        }
        if (blk == 28) {
            CHECK(shell.enqueueIsrCommand(SetTrackMuteCmd{1u, false}).has_value());
            CHECK(shell.enqueueIsrCommand(SetStutterCmd{true, 64u}).has_value());
        }
        if (blk == 36) {
            CHECK(shell.enqueueIsrCommand(SetStutterCmd{false, 0u}).has_value());
            CHECK(shell.enqueueIsrCommand(StopTransportCmd{}).has_value());
        }
        if (blk == 44) {
            CHECK(shell.enqueueIsrCommand(StartTransportCmd{0u}).has_value());
        }

        CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
        for (std::size_t i = 0; i < outL.size(); ++i) {
            CHECK(std::isfinite(outL[i]) && outL[i] >= -1.0f && outL[i] <= 1.0f);
            CHECK(std::isfinite(outR[i]) && outR[i] >= -1.0f && outR[i] <= 1.0f);
            energy += static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
        }
    }

    CHECK_EQUAL(64u, shell.isrStats().blocksProcessed);
    CHECK_EQUAL(64u * 128u, shell.isrStats().framesRendered);
    CHECK_EQUAL(7u, shell.isrStats().commandsApplied);
    CHECK(shell.isrStats().eventsScheduled > 0u);
    CHECK(shell.transportPlaying());
    CHECK(energy > 0.5);
}

TEST(Layer4PlatformAndSafety, WavCodecRoundTrips16Bit24BitFloatAndRejectsMalformed) {
    using namespace deluge::adapters::media;

    // 1. 16-bit stereo encode -> decode roundtrip.
    std::vector<float> l(64), r(64);
    for (std::size_t i = 0; i < 64; ++i) {
        l[i] = static_cast<float>(std::sin(6.283185307179586 * static_cast<double>(i) / 32.0) * 0.75);
        r[i] = static_cast<float>(std::cos(6.283185307179586 * static_cast<double>(i) / 32.0) * 0.5);
    }
    auto wav16 = encodeStereoWav16(l, r, 44100u);
    CHECK(wav16.has_value());
    auto dec16 = decodeWavBytes(*wav16);
    CHECK(dec16.has_value());
    CHECK_EQUAL(44100u, dec16->sampleRate);
    CHECK_EQUAL(2u, dec16->sourceChannels);
    CHECK_EQUAL(16u, dec16->bitsPerSample);
    CHECK_EQUAL(64u, dec16->left.size());
    for (std::size_t i = 0; i < 64; ++i) {
        CHECK(std::abs(dec16->left[i] - l[i]) < 0.001f);
        CHECK(std::abs(dec16->right[i] - r[i]) < 0.001f);
    }

    // 2. 24-bit mono PCM decode with unknown JUNK chunk skipped cleanly.
    std::vector<std::uint8_t> wav24 = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'J','U','N','K', 4,0,0,0, 1,2,3,4,
        'f','m','t',' ', 16,0,0,0, 1,0, 1,0, 0x44,0xAC,0,0, 0xCC,0x04,2,0, 3,0, 24,0,
        'd','a','t','a', 6,0,0,0,
        0x00, 0x00, 0x40, // +0.5 in signed 24-bit
        0x00, 0x00, 0xC0  // -0.5 in signed 24-bit
    };
    auto dec24 = decodeWavBytes(wav24);
    CHECK(dec24.has_value());
    CHECK_EQUAL(24u, dec24->bitsPerSample);
    CHECK_EQUAL(2u, dec24->monoSamples.size());
    CHECK(std::abs(dec24->monoSamples[0] - 0.5f) < 0.001f);
    CHECK(std::abs(dec24->monoSamples[1] + 0.5f) < 0.001f);

    // 3. 32-bit IEEE float mono decode.
    std::vector<std::uint8_t> wavF = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'f','m','t',' ', 16,0,0,0, 3,0, 1,0, 0x44,0xAC,0,0, 0x10,0xB1,2,0, 4,0, 32,0,
        'd','a','t','a', 4,0,0,0, 0,0,0,0
    };
    const float sampleVal = -0.25f;
    std::memcpy(wavF.data() + wavF.size() - 4, &sampleVal, sizeof(float));
    auto decF = decodeWavBytes(wavF);
    CHECK(decF.has_value());
    CHECK_EQUAL(32u, decF->bitsPerSample);
    CHECK(std::abs(decF->monoSamples[0] + 0.25f) < 0.0001f);

    // 4. Malformed, truncated, and frame-limit rejections.
    std::array<std::uint8_t, 4> tiny{1, 2, 3, 4};
    CHECK(!decodeWavBytes(tiny).has_value());
    auto truncated = std::span<const std::uint8_t>(wav16->data(), wav16->size() - 5);
    CHECK(!decodeWavBytes(truncated).has_value());
    CHECK(!decodeWavBytes(*wav16, 16u).has_value()); // exceeds maxFrames=16
}

TEST(Layer4PlatformAndSafety, MultiTrackXmlHydrationWithRealWavSamplesAndHostSandbox) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "deluge_ddd_layer4_host_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "SONGS", ec);
    fs::create_directories(root / "SAMPLES", ec);

    std::vector<float> hit(512, 0.0f);
    for (std::size_t i = 0; i < 512; ++i) {
        hit[i] = static_cast<float>(std::sin(6.283185307179586 * static_cast<double>(i) / 32.0) * 0.8);
    }
    auto wavBytes = *deluge::adapters::media::encodeStereoWav16(hit, hit, 44100u);
    {
        std::ofstream ofs(root / "SAMPLES" / "HIT.WAV", std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(wavBytes.data()), static_cast<std::streamsize>(wavBytes.size()));
    }

    const std::string xml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"919\">\n"
        "  <instruments>\n"
        "    <sound name=\"Lead\"><osc1 type=\"saw\" /><osc2 type=\"square\" /></sound>\n"
        "    <sound name=\"FmBass\" mode=\"fm\"><osc1 type=\"fm\" /></sound>\n"
        "    <sound name=\"WtPad\"><osc1 type=\"wavetable\" /></sound>\n"
        "    <kit name=\"MyKit\"><soundSources><sound name=\"Hit\"><osc1 type=\"sample\" fileName=\"samples/hit.wav\" /></sound></soundSources></kit>\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"-1\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"Lead\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"60\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"FmBass\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"48\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"WtPad\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"55\" noteDataWithLift=\"0x0000000000000008644014\" /></noteRows></instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"MyKit\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"36\" length=\"4\" noteDataWithLift=\"0x0000000000000002784014\" /></noteRows></instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";
    {
        std::ofstream ofs(root / "SONGS" / "TEST.XML", std::ios::binary);
        ofs << xml;
    }

    deluge::host::HostDirectoryStorageBackend hostStore(root);
    auto loaded = DelugeApplicationShell::createFromSongFile("/songs/test.xml", hostStore);
    CHECK(loaded.has_value());
    auto& [shell, summary] = *loaded;
    CHECK_EQUAL(4u, summary.hydratedTracks);
    CHECK_EQUAL(1u, summary.wavSamplesLoaded);
    CHECK(*shell.hydratedEngineKind(0) == HydratedEngineKind::Subtractive);
    CHECK(*shell.hydratedEngineKind(1) == HydratedEngineKind::Fm);
    CHECK(*shell.hydratedEngineKind(2) == HydratedEngineKind::Wavetable);
    CHECK(*shell.hydratedEngineKind(3) == HydratedEngineKind::SampleKit);

    std::array<float, 128> outL{}, outR{};
    double e = 0.0;
    for (int b = 0; b < 24; ++b) {
        CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
        for (std::size_t i = 0; i < 128; ++i) e += static_cast<double>(outL[i]) * outL[i];
    }
    CHECK(e > 0.1);

    // Host storage refuses direct write outside /DELUGE_DDD/ and redirects saveSongSandboxed safely.
    CHECK(!hostStore.writeTextFile("/SONGS/TEST.XML", "OVERWRITE").has_value());
    auto saved = shell.saveSongSandboxed("/SONGS/TEST.XML", hostStore);
    CHECK(saved.has_value());
    CHECK(*saved == "/DELUGE_DDD/SONGS/TEST.XML");
    CHECK(*hostStore.readTextFile("/SONGS/TEST.XML") == xml);

    fs::remove_all(root, ec);
}

TEST(Layer4PlatformAndSafety, OledFramebufferRenders128x48StatusAndSongBrowserDeterministically) {
    using namespace deluge::adapters::ui;

    OledFramebuffer fb;
    CHECK_EQUAL(768u, fb.bytes().size());

    OledStatusSnapshot snap{};
    snap.songName = "SONG001.XML";
    snap.bpm = 128;
    snap.trackCount = 4;
    snap.playing = true;
    snap.sdMounted = true;
    snap.maxIsrUs = 420;
    renderOledStatusScreen(fb, snap);

    // Header separator line at y=10 (page 1, bit 2) must be set across width.
    CHECK(fb.getPixel(0, 10));
    CHECK(fb.getPixel(64, 10));
    CHECK(fb.getPixel(127, 10));
    // Out-of-bounds access returns false safely without crashing.
    CHECK(!fb.getPixel(128, 0));
    CHECK(!fb.getPixel(0, 48));

    std::size_t litStatus = 0;
    for (std::uint8_t b : fb.bytes()) litStatus += (b != 0u) ? 1u : 0u;
    CHECK(litStatus > 150u);

    // Song browser renders highlighted inverted selection band.
    const std::array<std::string_view, 3> songs{"TRACK_A.XML", "TRACK_B.XML", "TRACK_C.XML"};
    renderOledSongBrowser(fb, songs, 1u);
    // Selection row 1 spans y=[24..34); background pixels outside glyphs become lit via invertRowBand.
    CHECK(fb.getPixel(120, 25));
}

TEST(Layer4PlatformAndSafety, Official4xHexParamsFractionalBpmAndLiveSpscControls) {
    // Official 4.x XML uses 0xXXXXXXXX signed hex for <defaultParams> and
    // timePerTimerTick + timerTickFraction + insideWorldTickMagnitude for BPM.
    // 140 BPM at magnitude 0 -> 110250 / 140 = 787.5 -> int=787, frac=0x80000000 (2147483648).
    const std::string xml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"787\" timerTickFraction=\"2147483648\" insideWorldTickMagnitude=\"0\">\n"
        "  <instruments>\n"
        "    <sound name=\"HexLead\">\n"
        "      <osc1 type=\"saw\" />\n"
        "      <defaultParams env1Attack=\"0x80000000\" lpfFrequency=\"0x00000000\" lpfResonance=\"0x20000000\" volume=\"0x40000000\" pan=\"0x00000000\" reverbAmount=\"0x20000000\" delayFeedback=\"0x00000000\" />\n"
        "    </sound>\n"
        "  </instruments>\n"
        "  <sections><section id=\"0\" numRepeats=\"-1\" /></sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"HexLead\" length=\"8\" section=\"0\"><noteRows><noteRow y=\"60\" noteDataWithLift=\"0x0000000000000004644014\" /></noteRows></instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";

    auto imported = deluge::adapters::persistence::importOfficialSongXml(xml);
    CHECK(imported.has_value());
    CHECK_EQUAL(140u, imported->bpm);
    CHECK_EQUAL(1u, imported->trackPatches.size());
    CHECK(imported->trackPatches[0].lpfFrequency.has_value());
    CHECK_EQUAL(0, *imported->trackPatches[0].lpfFrequency);
    CHECK(imported->trackPatches[0].volume.has_value());
    CHECK_EQUAL(0x40000000, *imported->trackPatches[0].volume);

    auto shellRes = DelugeApplicationShell::create(
        imported->project, imported->trackPatches, *SampleRate::create(44100), *BPM::create(imported->bpm), *TicksPerQuarter::create(24));
    CHECK(shellRes.has_value());
    auto& shell = *shellRes;
    CHECK_EQUAL(140u, shell.currentBpm());
    CHECK_EQUAL(1u, shell.trackStepMask16(0)); // onset at tick 0 -> bit 0

    // Live BPM, filter cutoff/resonance, FX send, and audition commands work cleanly.
    CHECK(shell.enqueueIsrCommand(SetTempoBpmCmd{160u}).has_value());
    CHECK(shell.enqueueIsrCommand(SetTrackFilterCmd{1u, 0.30f, 0.45f}).has_value());
    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{1u, 64u, 110u}).has_value());

    std::array<float, 128> outL{}, outR{};
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(160u, shell.currentBpm());
    DOUBLES_EQUAL(0.30, shell.trackCutoffNormalized(0), 0.01);
    DOUBLES_EQUAL(0.45, shell.trackResonanceNormalized(0), 0.01);

    // Audition release + more blocks produce finite non-silent audio without jumping backwards.
    const auto prevTick = shell.transportTick().value();
    CHECK(shell.enqueueIsrCommand(AuditionNoteOffCmd{1u, 64u}).has_value());
    double energy = 0.0;
    for (int i = 0; i < 8; ++i) {
        CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
        for (float s : outL) energy += static_cast<double>(s) * s;
    }
    CHECK(shell.transportTick().value() >= prevTick);
    CHECK(energy > 0.01);
}

TEST(Layer4PlatformAndSafety, PadGridRgbPicProtocolEncodersAndDinMidiParser) {
    using namespace deluge::adapters::ui;
    using namespace deluge::adapters::io;

    // 1. Pad grid render + PIC 49-byte column pair packet + PIC pad byte decode.
    PadGridRgbFrame grid;
    PadGridSessionSnapshot snap{};
    snap.trackCount = 2;
    snap.selectedTrack = 0;
    snap.activeSection = 1;
    snap.playheadCol = 3;
    snap.playing = true;
    snap.trackMuted[1] = true;
    snap.activeStepMask[0] = 0x0005u;
    renderPadGridSession(grid, snap);

    // Playhead column 3 on active tracks is white; muted sidebar col 16 row 1 is amber.
    const PadRgb expectedWhite{255, 255, 255};
    CHECK(grid.get(3, 0) == expectedWhite);
    CHECK(grid.get(16, 0).g > 150);
    CHECK(grid.get(16, 1).r > 150);
    std::array<std::uint8_t, PadGridRgbFrame::kPicPairPacketBytes> pkt{};
    grid.encodePicColumnPairPacket(8u, pkt, 64u); // sidebar pair (cols 16 & 17)
    CHECK_EQUAL(9u, pkt[0]); // SET_COLOUR_FOR_TWO_COLUMNS (1) + 8

    auto p00 = decodePicPadByte(0u);
    CHECK(p00.has_value() && p00->x == 0u && p00->y == 0u);
    auto p17_7 = decodePicPadByte(143u); // row 7, odd col 17
    CHECK(p17_7.has_value() && p17_7->x == 17u && p17_7->y == 7u);
    CHECK(!decodePicPadByte(144u).has_value()); // button range starts at 144

    // 2. Quadrature encoder 4-edge full detent cycles (CW: 00->10->11->01->00 = +1, CCW = -1).
    QuadratureEncoderState enc;
    enc.initialize(false, false);
    enc.observe(true, false, false);
    enc.observe(true, true, false);
    enc.observe(false, true, false);
    enc.observe(false, false, false);
    const int cwDetent = enc.consumeDetents(4);
    CHECK_EQUAL(1, cwDetent);
    enc.observe(false, true, false);
    enc.observe(true, true, false);
    enc.observe(true, false, false);
    enc.observe(false, false, false);
    const int ccwDetent = enc.consumeDetents(4);
    CHECK_EQUAL(-1, ccwDetent);

    // 3. 5-pin DIN MIDI byte parser: Note On + interleaved Clock 0xF8 + running status vel 0 Note Off.
    DinMidiByteParser midi;
    CHECK(!midi.feed(0x90u).has_value());
    CHECK(!midi.feed(60u).has_value());
    auto clk = midi.feed(0xF8u); // Real-time interleaved mid-message!
    CHECK(clk.has_value() && clk->kind == DinMidiEventKind::ClockPulse);
    auto on = midi.feed(100u);
    CHECK(on.has_value() && on->kind == DinMidiEventKind::NoteOn && on->data1 == 60u && on->data2 == 100u);
    // Running status Note On with velocity 0 -> Note Off!
    CHECK(!midi.feed(60u).has_value());
    auto off = midi.feed(0u);
    CHECK(off.has_value() && off->kind == DinMidiEventKind::NoteOff && off->data1 == 60u);
    auto startEv = midi.feed(0xFAu);
    CHECK(startEv.has_value() && startEv->kind == DinMidiEventKind::Start);
}

TEST(Layer4PlatformAndSafety, QuintVerifiedTempoPhaseContinuityAndAuditionLifecycle) {
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(16), std::array{n1});
    const auto tr = *Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{clip}});
    const auto sec = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1)});
    auto proj = Project::create(std::array{tr}, std::array{sec});
    CHECK(proj.has_value());

    deluge::adapters::persistence::ImportedPatchSummary patch{};
    patch.name = "Saw";
    patch.osc1Type = "saw";
    auto shellRes = DelugeApplicationShell::create(
        std::move(*proj), {patch}, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    CHECK(shellRes.has_value());
    auto& shell = *shellRes;

    std::array<float, 128> outL{}, outR{};

    // 1. Continuous live Tempo knob ramp (SetTempoBpmCmd on EVERY 128-frame block for 32 blocks):
    //    sub-tick phase MUST accumulate without starvation so tickCursor advances monotonically!
    for (std::uint16_t step = 0; step < 32u; ++step) {
        CHECK(shell.enqueueIsrCommand(SetTempoBpmCmd{static_cast<std::uint16_t>(120u + step)}).has_value());
        CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    }
    CHECK(shell.transportTick().value() >= 4u);

    // 2. Audition Note-On AFTER tickCursor > 0 (previously failed mapSampleEventsInto with onset=0!),
    //    plus duplicate re-trigger on same pitch and stray Note-Off for an unheld pitch.
    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{1u, 64u, 110u}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(1u, shell.activeAuditionCount(0));

    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{1u, 64u, 90u}).has_value());
    CHECK(shell.enqueueIsrCommand(AuditionNoteOffCmd{1u, 72u}).has_value()); // stray Off -> no-op
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(1u, shell.activeAuditionCount(0));

    // 3. Track mute releases held auditions cleanly; subsequent Note-Off is a safe no-op.
    CHECK(shell.enqueueIsrCommand(SetTrackMuteCmd{1u, true}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(0u, shell.activeAuditionCount(0));
    CHECK(shell.enqueueIsrCommand(AuditionNoteOffCmd{1u, 64u}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());

    // 4. StopTransport and ReleaseAllAudition (PIC NO_PRESSES) release all held auditions cleanly.
    CHECK(shell.enqueueIsrCommand(SetTrackMuteCmd{1u, false}).has_value());
    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{1u, 67u, 100u}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(1u, shell.activeAuditionCount(0));
    CHECK(shell.enqueueIsrCommand(StopTransportCmd{}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(0u, shell.activeAuditionCount(0));

    CHECK(shell.enqueueIsrCommand(AuditionNoteOnCmd{1u, 69u, 105u}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(1u, shell.activeAuditionCount(0));
    CHECK(shell.enqueueIsrCommand(ReleaseAllAuditionCmd{}).has_value());
    CHECK(shell.processAudioIsrBlock({outL, outR}).has_value());
    CHECK_EQUAL(0u, shell.activeAuditionCount(0));
}
