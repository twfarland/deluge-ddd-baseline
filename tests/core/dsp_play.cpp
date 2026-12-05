// SPDX-License-Identifier: GPL-3.0-or-later
#include "legacy_voice_engine.hpp"
#include "official_xml_importer.hpp"
#include "project.hpp"
#include "rt_step.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint64_t fnv1aQ31(std::span<const std::int32_t> samples) noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    for (const std::int32_t s : samples) {
        const auto u = static_cast<std::uint32_t>(s);
        for (int b = 0; b < 4; ++b) {
            h ^= static_cast<std::uint8_t>((u >> (b * 8)) & 0xFFU);
            h *= 1099511628211ULL;
        }
    }
    return h;
}

} // namespace

int main() {
    using namespace deluge::core;
    using namespace deluge::audio;
    using namespace deluge::adapters::dsp;
    using namespace deluge::adapters::persistence;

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
        std::cerr << "Failed to import official 4.1.4 song fixture\n";
        return 1;
    }

    auto basePatch = translateImportedPatch(imported->trackPatches[0]);
    if (!basePatch) {
        std::cerr << "Failed to translate imported patch\n";
        return 1;
    }
    PatchOverride clipOverride{};
    clipOverride.releaseFrames = 48U;
    auto patch = applyPatchOverride(*basePatch, clipOverride);
    if (!patch) {
        std::cerr << "Failed to apply clip override\n";
        return 1;
    }

    const auto* synthClip = std::get_if<SynthClip>(&imported->project.tracks()[0].clips()[0]);
    if (!synthClip) {
        std::cerr << "Expected SynthClip on Track 0 Clip 0\n";
        return 1;
    }

    auto player = rt::RtClipPlayer::create(
        synthClip->clip, ActivationId::create(1).value(), AbsoluteTick::create(0).value(), 16);
    if (!player) {
        std::cerr << "Failed to create RtClipPlayer\n";
        return 1;
    }

    const auto rate = SampleRate::create(44100).value();
    const SampleClock clock{
        rate,
        BPM::create(120).value(),
        TicksPerQuarter::create(24).value(),
        AbsoluteTick::create(0).value(),
        SampleFrame::create(0).value()};

    const TimedEvent dummyTimed{AbsoluteTick::create(0).value(), EventKind::Off,
                                {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                Pitch::create(0).value(), Velocity::create(1).value()};
    std::vector<TimedEvent> timedBuf(128, dummyTimed);
    const std::array<int, 8> tickets = {5, 10, 5, 10, 5, 10, 5, 10};
    auto sched = player->scheduleInto(
        AbsoluteTick::create(0).value(), AbsoluteTick::create(24).value(),
        tickets, timedBuf, SchedulingLimits{128, 16, 128});
    if (!sched) {
        std::cerr << "RT scheduleInto failed\n";
        return 1;
    }

    const SampleEvent dummySample{SampleFrame::create(0).value(), EventKind::Off,
                                  {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                  Pitch::create(0).value(), Velocity::create(1).value()};
    std::vector<SampleEvent> sampleBuf(128, dummySample);
    auto mapped = rt::mapSampleEventsInto(
        clock, std::span<const TimedEvent>(timedBuf.data(), sched->eventCount), sampleBuf);
    if (!mapped) {
        std::cerr << "RT mapSampleEventsInto failed\n";
        return 1;
    }

    // Render 22050 frames (one full 24-tick beat at 120 BPM / 44.1 kHz) in 256-frame RT blocks.
    constexpr std::size_t kTotalFrames = 22050;
    constexpr std::size_t kBlockSize = 256;

    auto engA = LegacyFixedPointVoiceEngine::create(rate, *patch, SampleFrame::create(0).value(), 8);
    auto engB = LegacyFixedPointVoiceEngine::create(rate, *patch, SampleFrame::create(0).value(), 8);
    if (!engA || !engB) {
        std::cerr << "Failed to create LegacyFixedPointVoiceEngine\n";
        return 1;
    }

    std::vector<std::int32_t> q31A(kTotalFrames, 0);
    std::vector<std::int32_t> q31B(kTotalFrames, 0);

    // Run A: single unsplit block
    {
        std::vector<SampleEvent> win;
        for (std::size_t i = 0; i < *mapped; ++i) {
            if (sampleBuf[i].frame.value() < kTotalFrames) {
                win.push_back(sampleBuf[i]);
            }
        }
        auto r = engA->renderBlockQ31(
            SampleFrame::create(0).value(), SampleFrame::create(kTotalFrames).value(), win, q31A);
        if (!r) {
            std::cerr << "Unsplit renderBlockQ31 failed\n";
            return 1;
        }
    }

    // Run B: partitioned 256-frame RT blocks
    for (std::size_t pos = 0; pos < kTotalFrames; pos += kBlockSize) {
        const std::size_t end = std::min(pos + kBlockSize, kTotalFrames);
        std::vector<SampleEvent> win;
        for (std::size_t i = 0; i < *mapped; ++i) {
            if (sampleBuf[i].frame.value() >= pos && sampleBuf[i].frame.value() < end) {
                win.push_back(sampleBuf[i]);
            }
        }
        auto r = engB->renderBlockQ31(
            SampleFrame::create(pos).value(), SampleFrame::create(end).value(),
            win, std::span<std::int32_t>(q31B.data() + pos, end - pos));
        if (!r) {
            std::cerr << "Partitioned renderBlockQ31 failed at frame " << pos << "\n";
            return 1;
        }
    }

    const std::uint64_t hashA = fnv1aQ31(q31A);
    const std::uint64_t hashB = fnv1aQ31(q31B);
    if (hashA != hashB) {
        std::cerr << "Determinism mismatch: unsplit=" << hashA << " partitioned=" << hashB << "\n";
        return 1;
    }

    double sumSq = 0.0;
    double peak = 0.0;
    for (const std::int32_t s : q31A) {
        const double f = static_cast<double>(s) / 2147483648.0;
        peak = std::max(peak, std::fabs(f));
        sumSq += f * f;
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(kTotalFrames));
    if (peak <= 0.05 || peak > 1.0 || rms <= 0.01) {
        std::cerr << "Unexpected PCM level: peak=" << peak << " rms=" << rms << "\n";
        return 1;
    }

    std::cout << "CoreDspPlay PASS: frames=" << kTotalFrames
              << " events=" << *mapped
              << " activeVoicesEnd=" << engA->activeVoiceCount()
              << " peak=" << peak
              << " rms=" << rms
              << " fnv1aQ31=0x" << std::hex << hashA << std::dec << "\n";
    return 0;
}
