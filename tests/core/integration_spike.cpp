// SPDX-License-Identifier: GPL-3.0-or-later
// T029: First end-to-end ARMv7-A/QEMU & host integration spike with memory & deadline telemetry.
#include "legacy_voice_engine.hpp"
#include "midi_cv_adapters.hpp"
#include "official_xml_importer.hpp"
#include "project.hpp"
#include "rt_step.hpp"
#include "semantic_ui.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

int main() {
    using namespace deluge::core;
    using namespace deluge::audio;
    using namespace deluge::adapters::persistence;
    using namespace deluge::adapters::dsp;
    using namespace deluge::adapters::io;
    using namespace deluge::adapters::ui;

    // 1. Import official 4.1.4 song fixture.
    const std::string path = std::string(DELUGE_FIXTURES_DIR) + "/song_official_414.xml";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::cerr << "Failed to open fixture: " << path << "\n";
        return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    auto imported = importOfficialSongXml(ss.str());
    if (!imported || imported->trackPatches.empty()) {
        std::cerr << "Failed to import official 4.1.4 song\n";
        return 1;
    }

    const auto* synthClip = std::get_if<SynthClip>(&imported->project.tracks()[0].clips()[0]);
    if (!synthClip) {
        std::cerr << "Expected SynthClip on Track 0 Clip 0\n";
        return 1;
    }

    // 2. Drive semantic UI/gesture adapters (OLED + Classic Numeric + 16x8 Pad Grid).
    ClipGridViewState view{};
    view.ticksPerCol = 6;
    view.basePitch = 60;
    view.transportRunning = false;
    auto stoppedAct = SemanticGestureInterpreter::handleGridPad(synthClip->clip, view, PadCoord{0, 0}, true);
    if (stoppedAct.size() != 2U) {
        std::cerr << "CORE-012 stopped step audition invariant failed\n";
        return 1;
    }
    view.transportRunning = true;
    const auto grid = renderClipGridView(synthClip->clip, view, *TickPosition::create(0));
    const auto oled = renderOledDisplay(synthClip->clip, view);
    const auto num = renderNumericDisplay(synthClip->clip, view);
    if (grid.cells[0][0] != PadVisualRole::NoteHead || oled.statusTag != "PLAY" || !num.dots[3]) {
        std::cerr << "UI view model invariant failed\n";
        return 1;
    }

    // 3. Prepare RT scheduler + legacy Q31 DSP voice engine + MIDI/CV adapters.
    auto patch = translateImportedPatch(imported->trackPatches[0]);
    if (!patch) {
        std::cerr << "Patch translation failed\n";
        return 1;
    }
    const auto rate = SampleRate::create(44100).value();
    const SampleClock clock{
        rate, BPM::create(120).value(), TicksPerQuarter::create(24).value(),
        AbsoluteTick::create(0).value(), SampleFrame::create(0).value()};

    auto player = rt::RtClipPlayer::create(
        synthClip->clip, ActivationId::create(1).value(), AbsoluteTick::create(0).value(), 16);
    auto engine = LegacyFixedPointVoiceEngine::create(rate, *patch, SampleFrame::create(0).value(), 8);
    if (!player || !engine) {
        std::cerr << "Failed to initialize RT player/engine\n";
        return 1;
    }

    // 4. Steady-state RT loop: 100 blocks x 128 frames (~2.902 ms/block @ 44.1 kHz).
    constexpr std::size_t kBlocks = 100;
    constexpr std::size_t kBlockFrames = 128;
    constexpr double kBlockBudgetUs = (static_cast<double>(kBlockFrames) / 44100.0) * 1'000'000.0;

    const TimedEvent dummyTimed{AbsoluteTick::create(0).value(), EventKind::Off,
                                {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                Pitch::create(0).value(), Velocity::create(1).value()};
    const SampleEvent dummySample{SampleFrame::create(0).value(), EventKind::Off,
                                  {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                  Pitch::create(0).value(), Velocity::create(1).value()};
    std::vector<TimedEvent> timedBuf(64, dummyTimed);
    std::vector<SampleEvent> sampleBuf(64, dummySample);
    std::array<float, kBlockFrames> pcmBuf{};
    const std::array<int, 16> tickets = {5, 10, 5, 10, 5, 10, 5, 10, 5, 10, 5, 10, 5, 10, 5, 10};

    // Pre-schedule 1 full loop of events (24 ticks = 22,050 frames > 100 * 128 = 12,800 frames).
    auto sched = player->scheduleInto(
        AbsoluteTick::create(0).value(), AbsoluteTick::create(24).value(),
        tickets, timedBuf, SchedulingLimits{64, 16, 64});
    if (!sched) {
        std::cerr << "RT scheduleInto failed\n";
        return 1;
    }
    auto mapped = rt::mapSampleEventsInto(
        clock, std::span<const TimedEvent>(timedBuf.data(), sched->eventCount), sampleBuf);
    if (!mapped) {
        std::cerr << "RT mapSampleEventsInto failed\n";
        return 1;
    }

    double minUs = std::numeric_limits<double>::max();
    double maxUs = 0.0;
    double sumUs = 0.0;
    std::size_t totalFrames = 0;

    for (std::size_t b = 0; b < kBlocks; ++b) {
        const std::uint64_t fBegin = b * kBlockFrames;
        const std::uint64_t fEnd = fBegin + kBlockFrames;
        // Slice events for this block without allocating.
        std::size_t evStart = 0;
        while (evStart < *mapped && sampleBuf[evStart].frame.value() < fBegin) {
            ++evStart;
        }
        std::size_t evEnd = evStart;
        while (evEnd < *mapped && sampleBuf[evEnd].frame.value() < fEnd) {
            ++evEnd;
        }

        const auto t0 = std::chrono::steady_clock::now();
        auto r = engine->renderBlock(
            SampleFrame::create(fBegin).value(),
            SampleFrame::create(fEnd).value(),
            std::span<const SampleEvent>(sampleBuf.data() + evStart, evEnd - evStart),
            pcmBuf);
        const auto t1 = std::chrono::steady_clock::now();

        if (!r) {
            std::cerr << "renderBlock failed at block " << b << "\n";
            return 1;
        }
        totalFrames += r->framesRendered;
        const double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
        minUs = std::min(minUs, us);
        maxUs = std::max(maxUs, us);
        sumUs += us;
    }

    const double avgUs = sumUs / static_cast<double>(kBlocks);
    std::cout << "CoreIntegrationSpike PASS (timing: hardware-unverified host/QEMU telemetry)\n"
              << "  OLED: [" << oled.title << " | " << oled.detail << " | " << oled.statusTag << "]\n"
              << "  Numeric: [" << std::string(num.chars.begin(), num.chars.end()) << "]\n"
              << "  Blocks: " << kBlocks << " x " << kBlockFrames << " frames (" << totalFrames << " total)\n"
              << "  Audio budget @ 44.1kHz: " << kBlockBudgetUs << " us/block\n"
              << "  Observed wall-clock (us/block): min=" << minUs << " avg=" << avgUs << " max=" << maxUs << "\n"
              << "  sizeof(RtClipPlayer)=" << sizeof(rt::RtClipPlayer)
              << " sizeof(LegacyFixedPointVoiceEngine)=" << sizeof(LegacyFixedPointVoiceEngine)
              << " sizeof(ClipGridViewState)=" << sizeof(ClipGridViewState) << "\n";
    return 0;
}
