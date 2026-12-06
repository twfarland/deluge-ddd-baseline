// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform_shell.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deluge::core;
using namespace deluge::adapters::platform;

namespace {

void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

class BatteryStorage final : public PlatformStorageBackend {
public:
    std::map<std::string, std::string> files;

    std::expected<std::string, std::string> readTextFile(std::string_view normalizedPath) const override {
        auto it = files.find(std::string(normalizedPath));
        if (it == files.end()) return std::unexpected("not found");
        return it->second;
    }

    std::expected<void, std::string> writeTextFile(std::string_view normalizedPath, std::string_view content) override {
        files[std::string(normalizedPath)] = std::string(content);
        return {};
    }
};

Project makeSoakProject() {
    // Track 1: Section 0 clip (finite + correlated probability) & Section 1 clip (iteration 1-of-2).
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(110), FiniteGate{*TickDuration::create(6)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(6), *Pitch::create(64),
        *Velocity::create(95), FiniteGate{*TickDuration::create(4)},
        FreshPercent{*Percent::create(75)});
    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(12), *Pitch::create(67),
        *Velocity::create(105), FiniteGate{*TickDuration::create(4)},
        LatchedPercent{*Percent::create(75)});
    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(16), std::array{n1, n2, n3});

    const auto n4 = *Note::create(
        *NoteId::create(4), *TickPosition::create(0), *Pitch::create(72),
        *Velocity::create(100), FiniteGate{*TickDuration::create(8)},
        *Iteration::create(1, 2));
    const auto n5 = *Note::create(
        *NoteId::create(5), *TickPosition::create(8), *Pitch::create(69),
        *Velocity::create(100), FiniteGate{*TickDuration::create(8)}, Always{});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(16), std::array{n4, n5});

    // Track 2: Bass / FM voice.
    const auto b1 = *Note::create(
        *NoteId::create(6), *TickPosition::create(0), *Pitch::create(48),
        *Velocity::create(115), FiniteGate{*TickDuration::create(8)}, Always{});
    const auto b2 = *Note::create(
        *NoteId::create(7), *TickPosition::create(8), *Pitch::create(43),
        *Velocity::create(110), FiniteGate{*TickDuration::create(8)}, Always{});
    const auto c3 = *Clip::create(*ClipId::create(3), *TickDuration::create(16), std::array{b1, b2});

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

int main() {
    try {
        constexpr std::size_t kTotalBlocks = 10000; // 10,000 * 128 = 1,280,000 stereo frames (~29.02s @ 44.1 kHz)
        constexpr std::size_t kBlockFrames = DelugeApplicationShell::kHardwareBlockFrames;

        const auto proj = makeSoakProject();
        auto shell = *DelugeApplicationShell::create(
            proj, {}, *SampleRate::create(44100), *BPM::create(128), *TicksPerQuarter::create(24));

        BatteryStorage storage;
        const std::string userSentinel = "<song firmwareVersion=\"4.1.4\"><sentinel>KEEP_SAFE</sentinel></song>";
        storage.files["/SONGS/USER_LIVE.XML"] = userSentinel;

        std::array<float, kBlockFrames> outL{};
        std::array<float, kBlockFrames> outR{};
        std::vector<double> blockMicros;
        blockMicros.reserve(kTotalBlocks);

        double energyL = 0.0;
        double energyR = 0.0;
        double peakAbs = 0.0;

        for (std::size_t blk = 0; blk < kTotalBlocks; ++blk) {
            // Exercise realistic live performance control surface commands via lock-free SPSC ring.
            if (blk > 0 && (blk % 600) == 0) {
                const std::uint32_t nextSec = ((blk / 600) % 2 == 1) ? 1u : 0u;
                const std::uint64_t launchTick = shell.transportTick().value() + 16u;
                require(shell.enqueueIsrCommand({IsrCommandKind::LaunchSection, nextSec, launchTick, false}).has_value(),
                        "enqueue section launch");
            }
            if ((blk % 900) == 150) {
                require(shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 1u, 0u, true}).has_value(), "mute tr1");
            }
            if ((blk % 900) == 220) {
                require(shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 1u, 0u, false}).has_value(), "unmute tr1");
            }
            if ((blk % 1100) == 400) {
                require(shell.enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 128u, true}).has_value(), "stutter on");
            }
            if ((blk % 1100) == 440) {
                require(shell.enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 0u, false}).has_value(), "stutter off");
            }
            if (blk == 5000) {
                require(shell.enqueueIsrCommand({IsrCommandKind::StopTransport, 0u, 0u, false}).has_value(), "stop mid-soak");
            }
            if (blk == 5020) {
                require(shell.enqueueIsrCommand({IsrCommandKind::StartTransport, 0u, 0u, false}).has_value(), "restart mid-soak");
            }

            // Mid-soak SD sandboxed save check (main-loop operation).
            if (blk == 4000 || blk == 9999) {
                auto saved = shell.saveSongSandboxed("/SONGS/USER_LIVE.XML", storage);
                require(saved.has_value() && *saved == "/DELUGE_DDD/SONGS/USER_LIVE.XML", "sandboxed save path");
                require(storage.files["/SONGS/USER_LIVE.XML"] == userSentinel, "user original untouched");
                auto reloaded = shell.loadSongReadOnly("/DELUGE_DDD/SONGS/USER_LIVE.XML", storage);
                require(reloaded.has_value() && reloaded->project.tracks().size() == 2u, "reload sandboxed XML");
            }

            const auto tStart = std::chrono::steady_clock::now();
            require(shell.processAudioIsrBlock({outL, outR}).has_value(), "processAudioIsrBlock");
            const auto tEnd = std::chrono::steady_clock::now();
            const double us = std::chrono::duration<double, std::micro>(tEnd - tStart).count();
            blockMicros.push_back(us);

            for (std::size_t i = 0; i < kBlockFrames; ++i) {
                require(std::isfinite(outL[i]) && outL[i] >= -1.0f && outL[i] <= 1.0f, "finite bounded L");
                require(std::isfinite(outR[i]) && outR[i] >= -1.0f && outR[i] <= 1.0f, "finite bounded R");
                energyL += static_cast<double>(outL[i]) * outL[i];
                energyR += static_cast<double>(outR[i]) * outR[i];
                peakAbs = std::max(peakAbs, static_cast<double>(std::max(std::abs(outL[i]), std::abs(outR[i]))));
            }
        }

        require(shell.isrStats().blocksProcessed == kTotalBlocks, "exact block count");
        require(shell.isrStats().framesRendered == kTotalBlocks * kBlockFrames, "exact frame count");
        require(shell.isrStats().commandsApplied >= 40u, "commands applied");
        require(shell.isrStats().eventsScheduled >= 100u, "events scheduled");
        require(energyL > 10.0 && energyR > 10.0, "non-silent soak audio");

        std::sort(blockMicros.begin(), blockMicros.end());
        double sumUs = 0.0;
        for (double v : blockMicros) sumUs += v;
        const double avgUs = sumUs / static_cast<double>(blockMicros.size());
        const double p99Us = blockMicros[(blockMicros.size() * 99) / 100];
        const double maxUs = blockMicros.back();

        std::cout << "CoreLayer4Battery: 10000-block (~29.02s @ 44.1kHz) RT soak PASS | "
                  << "cmds=" << shell.isrStats().commandsApplied
                  << " events=" << shell.isrStats().eventsScheduled
                  << " peak=" << peakAbs
                  << " host_block_us(avg=" << avgUs << ", p99=" << p99Us << ", max=" << maxUs
                  << " vs 2902us RZ/A1L budget; hardware-unverified)\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "CoreLayer4Battery FAILED: " << e.what() << '\n';
        return 1;
    }
}
