// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_storage.hpp"
#include "platform_shell.hpp"
#include "wav_codec.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace deluge::core;
using namespace deluge::adapters::media;
using namespace deluge::adapters::platform;
using namespace deluge::host;

namespace {

void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

const char* engineKindName(HydratedEngineKind k) noexcept {
    switch (k) {
        case HydratedEngineKind::Subtractive: return "Subtractive";
        case HydratedEngineKind::Fm: return "2-op FM";
        case HydratedEngineKind::Wavetable: return "Wavetable";
        case HydratedEngineKind::SampleKit: return "Sample/Kit";
    }
    return "Unknown";
}

struct RenderReport final {
    std::size_t blocks{0};
    std::size_t frames{0};
    double peakAbs{0.0};
    double rms{0.0};
    double avgBlockUs{0.0};
    double maxBlockUs{0.0};
    std::vector<float> left;
    std::vector<float> right;
};

RenderReport renderSongSeconds(DelugeApplicationShell& shell, double seconds, std::uint32_t sampleRate) {
    constexpr std::size_t kBlock = DelugeApplicationShell::kHardwareBlockFrames;
    const std::size_t totalFrames = std::max<std::size_t>(
        kBlock, static_cast<std::size_t>(seconds * static_cast<double>(sampleRate)));
    const std::size_t totalBlocks = (totalFrames + kBlock - 1u) / kBlock;

    RenderReport rep{};
    rep.blocks = totalBlocks;
    rep.frames = totalBlocks * kBlock;
    rep.left.resize(rep.frames);
    rep.right.resize(rep.frames);

    std::array<float, kBlock> blkL{};
    std::array<float, kBlock> blkR{};
    double sumSq = 0.0;
    double sumUs = 0.0;

    for (std::size_t b = 0; b < totalBlocks; ++b) {
        const auto t0 = std::chrono::steady_clock::now();
        auto res = shell.processAudioIsrBlock({blkL, blkR});
        const auto t1 = std::chrono::steady_clock::now();
        require(res.has_value(), "processAudioIsrBlock failed during song audition");
        const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
        sumUs += us;
        rep.maxBlockUs = std::max(rep.maxBlockUs, us);

        for (std::size_t i = 0; i < kBlock; ++i) {
            require(std::isfinite(blkL[i]) && blkL[i] >= -1.0f && blkL[i] <= 1.0f, "non-finite/clipped L");
            require(std::isfinite(blkR[i]) && blkR[i] >= -1.0f && blkR[i] <= 1.0f, "non-finite/clipped R");
            rep.left[b * kBlock + i] = blkL[i];
            rep.right[b * kBlock + i] = blkR[i];
            const double al = std::abs(blkL[i]);
            const double ar = std::abs(blkR[i]);
            rep.peakAbs = std::max(rep.peakAbs, std::max(al, ar));
            sumSq += static_cast<double>(blkL[i]) * blkL[i] + static_cast<double>(blkR[i]) * blkR[i];
        }
    }
    rep.avgBlockUs = sumUs / static_cast<double>(totalBlocks);
    rep.rms = std::sqrt(sumSq / static_cast<double>(rep.frames * 2u));
    return rep;
}

int runSelfTest() {
    namespace fs = std::filesystem;
    const fs::path tmpRoot = fs::temp_directory_path() / "deluge_ddd_audition_selftest";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot / "SONGS", ec);
    fs::create_directories(tmpRoot / "SAMPLES" / "DRUMS", ec);

    // 1. Write a genuine 16-bit WAV kick sample into /SAMPLES/DRUMS/KICK.WAV.
    std::vector<float> kickL(2048), kickR(2048);
    for (std::size_t i = 0; i < 2048; ++i) {
        const double t = static_cast<double>(i) / 44100.0;
        const float v = static_cast<float>(std::sin(6.283185307179586 * 65.0 * t) * std::exp(-t * 18.0) * 0.85);
        kickL[i] = v;
        kickR[i] = v;
    }
    auto kickWav = encodeStereoWav16(kickL, kickR, 44100);
    require(kickWav.has_value(), "encode fixture kick WAV");
    {
        std::ofstream ofs(tmpRoot / "SAMPLES" / "DRUMS" / "KICK.WAV", std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(kickWav->data()), static_cast<std::streamsize>(kickWav->size()));
    }

    // 2. Write a 4-track official 4.1.4 XML song (Subtractive + FM + Wavetable + WAV-backed Kit).
    const std::string xml =
        "<song firmwareVersion=\"4.1.4\" timePerTimerTick=\"861\">\n"
        "  <instruments>\n"
        "    <sound name=\"LeadSub\">\n"
        "      <osc1 type=\"saw\" />\n"
        "      <osc2 type=\"square\" />\n"
        "      <defaultParams env1Attack=\"-1000000000\" env1Decay=\"0\" env1Sustain=\"1200000000\" env1Release=\"-600000000\" lpfFrequency=\"900000000\" lpfResonance=\"-1000000000\" />\n"
        "    </sound>\n"
        "    <sound name=\"BellFm\" mode=\"fm\">\n"
        "      <osc1 type=\"fm\" />\n"
        "    </sound>\n"
        "    <sound name=\"PadWt\">\n"
        "      <osc1 type=\"wavetable\" />\n"
        "    </sound>\n"
        "    <kit name=\"MainKit\">\n"
        "      <soundSources>\n"
        "        <sound name=\"Kick\"><osc1 type=\"sample\" fileName=\"SAMPLES/DRUMS/KICK.WAV\" /></sound>\n"
        "      </soundSources>\n"
        "    </kit>\n"
        "  </instruments>\n"
        "  <sections>\n"
        "    <section id=\"0\" numRepeats=\"-1\" />\n"
        "  </sections>\n"
        "  <sessionClips>\n"
        "    <instrumentClip instrumentPresetName=\"LeadSub\" length=\"16\" section=\"0\">\n"
        "      <noteRows><noteRow y=\"60\" noteDataWithLift=\"0x00000000000000046E40140000000800000004644014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"BellFm\" length=\"16\" section=\"0\">\n"
        "      <noteRows><noteRow y=\"67\" noteDataWithLift=\"0x00000004000000046440140000000C00000004644014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"PadWt\" length=\"16\" section=\"0\">\n"
        "      <noteRows><noteRow y=\"55\" noteDataWithLift=\"0x00000000000000105A4014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "    <instrumentClip instrumentPresetName=\"MainKit\" length=\"16\" section=\"0\">\n"
        "      <noteRows><noteRow y=\"36\" length=\"8\" noteDataWithLift=\"0x00000000000000027840140000000400000002704014\" /></noteRows>\n"
        "    </instrumentClip>\n"
        "  </sessionClips>\n"
        "</song>\n";
    {
        std::ofstream ofs(tmpRoot / "SONGS" / "DEMO.XML", std::ios::binary);
        ofs << xml;
    }

    HostDirectoryStorageBackend storage(tmpRoot);
    auto loaded = DelugeApplicationShell::createFromSongFile("/SONGS/DEMO.XML", storage);
    require(loaded.has_value(), "load + hydrate 4-track fixture song");
    auto& [shell, summary] = *loaded;
    require(summary.hydratedTracks == 4u, "4 tracks hydrated");
    require(summary.wavSamplesLoaded == 1u, "1 real WAV sample decoded from /SAMPLES/DRUMS/KICK.WAV");
    require(*shell.hydratedEngineKind(0) == HydratedEngineKind::Subtractive, "track 0 Subtractive");
    require(*shell.hydratedEngineKind(1) == HydratedEngineKind::Fm, "track 1 FM");
    require(*shell.hydratedEngineKind(2) == HydratedEngineKind::Wavetable, "track 2 Wavetable");
    require(*shell.hydratedEngineKind(3) == HydratedEngineKind::SampleKit, "track 3 SampleKit");

    const auto rep = renderSongSeconds(shell, 1.5, 44100u);
    require(rep.peakAbs > 0.05 && rep.rms > 0.01, "non-silent 4-track hydrated audio");

    // Verify WAV output encoding + roundtrip + sandboxed write inside /DELUGE_DDD/.
    auto wavOut = encodeStereoWav16(rep.left, rep.right, 44100u);
    require(wavOut.has_value(), "encode stereo 16-bit WAV");
    require(storage.writeBinaryFile("/DELUGE_DDD/RENDERS/DEMO.WAV", *wavOut).has_value(), "write WAV inside sandbox");
    require(!storage.writeBinaryFile("/SONGS/EVIL.WAV", *wavOut).has_value(), "refuse WAV outside sandbox");

    auto savedXml = shell.saveSongSandboxed("/SONGS/DEMO.XML", storage);
    require(savedXml.has_value() && *savedXml == "/DELUGE_DDD/SONGS/DEMO.XML", "copy-on-write sandboxed save");
    auto origReadBack = storage.readTextFile("/SONGS/DEMO.XML");
    require(origReadBack.has_value() && *origReadBack == xml, "original user /SONGS/DEMO.XML untouched");

    auto decodedOut = decodeWavBytes(*wavOut);
    require(decodedOut.has_value() && decodedOut->left.size() == rep.frames, "roundtrip rendered WAV");

    fs::remove_all(tmpRoot, ec);
    std::cout << "CoreSongAudition self-test PASS: 4 engines (Subtractive+FM+Wavetable+WAV-Kit), "
              << "bpm=" << summary.bpm << " wavLoaded=" << summary.wavSamplesLoaded
              << " frames=" << rep.frames << " peak=" << rep.peakAbs << " rms=" << rep.rms
              << " avg_block_us=" << rep.avgBlockUs << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc <= 1) {
            return runSelfTest();
        }

        std::string sdPath;
        std::string songPath;
        std::string outWavPath;
        double seconds = 8.0;
        bool batchAudit = false;

        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--sd" && i + 1 < argc) sdPath = argv[++i];
            else if (arg == "--song" && i + 1 < argc) songPath = argv[++i];
            else if (arg == "--out" && i + 1 < argc) outWavPath = argv[++i];
            else if (arg == "--seconds" && i + 1 < argc) seconds = std::stod(argv[++i]);
            else if (arg == "--batch-audit") batchAudit = true;
            else if (arg == "--help" || arg == "-h") {
                std::cout << "Usage:\n"
                          << "  CoreSongAudition                          (run self-test)\n"
                          << "  CoreSongAudition --sd <dir> --song /SONGS/X.XML --out out.wav [--seconds 8]\n"
                          << "  CoreSongAudition --sd <dir> --batch-audit [--seconds 4]\n";
                return 0;
            }
        }

        require(!sdPath.empty(), "--sd <directory> is required");
        HostDirectoryStorageBackend storage(sdPath);

        if (batchAudit) {
            const auto songs = storage.listSongs();
            std::size_t passed = 0, failed = 0;
            std::cout << "=== Batch Audit (" << songs.size() << " songs under " << sdPath << "/SONGS) ===\n";
            for (const auto& s : songs) {
                auto loaded = DelugeApplicationShell::createFromSongFile(s, storage);
                if (!loaded) {
                    ++failed;
                    std::cout << "[FAIL] " << s << " (import/hydrate error)\n";
                    continue;
                }
                auto& [shell, summary] = *loaded;
                const auto rep = renderSongSeconds(shell, seconds, 44100u);
                ++passed;
                std::cout << "[PASS] " << s
                          << " fw=" << (summary.firmwareVersion.empty() ? "?" : summary.firmwareVersion)
                          << " bpm=" << summary.bpm
                          << " tracks=" << summary.hydratedTracks
                          << " wavs=" << summary.wavSamplesLoaded
                          << " fallbacks=" << summary.synthFallbackSamples
                          << " diags=" << summary.diagnostics.size()
                          << " peak=" << rep.peakAbs
                          << " avg_us=" << rep.avgBlockUs << "\n";
            }
            std::cout << "Summary: " << passed << " passed, " << failed << " failed (0 SD writes performed).\n";
            return (failed == 0u) ? 0 : 1;
        }

        require(!songPath.empty(), "--song /SONGS/NAME.XML is required");
        auto loaded = DelugeApplicationShell::createFromSongFile(songPath, storage);
        require(loaded.has_value(), "Failed to import/hydrate requested song");
        auto& [shell, summary] = *loaded;
        const auto rep = renderSongSeconds(shell, seconds, 44100u);

        std::cout << "Song: " << songPath << " (fw=" << summary.firmwareVersion
                  << ", bpm=" << summary.bpm << ", tracks=" << summary.hydratedTracks
                  << ", wavSamples=" << summary.wavSamplesLoaded
                  << ", fallbackSamples=" << summary.synthFallbackSamples << ")\n";
        for (std::size_t i = 0; i < shell.hydratedTrackCount(); ++i) {
            std::cout << "  Track " << (i + 1u) << ": " << engineKindName(*shell.hydratedEngineKind(i)) << "\n";
        }
        for (const auto& d : summary.diagnostics) {
            std::cout << "  [Diag] " << d.field << ": " << d.message << "\n";
        }
        std::cout << "Rendered " << rep.frames << " frames (" << rep.blocks << " blocks): peak="
                  << rep.peakAbs << " rms=" << rep.rms
                  << " avg_us=" << rep.avgBlockUs << " max_us=" << rep.maxBlockUs << "\n";

        if (!outWavPath.empty()) {
            auto wavBytes = encodeStereoWav16(rep.left, rep.right, 44100u);
            require(wavBytes.has_value(), "encodeStereoWav16 failed");
            std::ofstream ofs(outWavPath, std::ios::binary | std::ios::trunc);
            require(static_cast<bool>(ofs), "Failed to open --out WAV path");
            ofs.write(reinterpret_cast<const char*>(wavBytes->data()),
                      static_cast<std::streamsize>(wavBytes->size()));
            std::cout << "Wrote stereo 16-bit WAV -> " << outWavPath << "\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "CoreSongAudition FAILED: " << e.what() << '\n';
        return 1;
    }
}
