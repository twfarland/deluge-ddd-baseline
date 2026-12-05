// SPDX-License-Identifier: GPL-3.0-or-later
#include "CppUTest/TestHarness.h"

#include "arranger.hpp"
#include "media_boundary.hpp"
#include "midi_cv_adapters.hpp"

#include <array>
#include <map>
#include <vector>

using namespace deluge::core;
using namespace deluge::core::media;
using namespace deluge::adapters::io;

namespace {

// Test fixture implementing pure SampleFrameReader + AudioCaptureSink without filesystem discovery.
class InMemoryMediaAdapter final : public SampleFrameReader, public AudioCaptureSink {
public:
    std::expected<void, MediaError> beginCapture(AssetId targetAsset, SampleRate rate) override {
        if (recording_) {
            return std::unexpected(MediaError::AlreadyRecording);
        }
        recording_ = true;
        recAsset_ = targetAsset;
        recRate_ = rate;
        recBuf_.clear();
        return {};
    }

    std::expected<std::size_t, MediaError> appendMonoFrames(std::span<const float> src) override {
        if (!recording_) {
            return std::unexpected(MediaError::NotRecording);
        }
        recBuf_.insert(recBuf_.end(), src.begin(), src.end());
        return src.size();
    }

    std::expected<SampleAssetMetadata, MediaError> finishCapture() override {
        if (!recording_) {
            return std::unexpected(MediaError::NotRecording);
        }
        recording_ = false;
        assets_[recAsset_.value()] = recBuf_;
        return SampleAssetMetadata{recAsset_, recRate_, 1U, *SampleFrame::create(recBuf_.size())};
    }

    std::expected<std::size_t, MediaError> readMonoFrames(
        AssetId assetId, SampleFrame startFrame, std::span<float> dst) const override {
        auto it = assets_.find(assetId.value());
        if (it == assets_.end()) {
            return std::unexpected(MediaError::AssetNotLoaded);
        }
        const auto& buf = it->second;
        if (startFrame.value() > buf.size()) {
            return std::unexpected(MediaError::ReadOutOfBounds);
        }
        const std::size_t avail = buf.size() - static_cast<std::size_t>(startFrame.value());
        const std::size_t count = std::min(avail, dst.size());
        for (std::size_t i = 0; i < count; ++i) {
            dst[i] = buf[static_cast<std::size_t>(startFrame.value()) + i];
        }
        return count;
    }

private:
    bool recording_{false};
    AssetId recAsset_{*AssetId::create(1)};
    SampleRate recRate_{*SampleRate::create(44100)};
    std::vector<float> recBuf_;
    std::map<std::uint64_t, std::vector<float>> assets_;
};

} // namespace

TEST_GROUP(T028_ArrangerMidiCvMedia) {};

TEST(T028_ArrangerMidiCvMedia, Core013ViewNavigationPreservesRunningModeAndTransitionsExplicitly) {
    TransportModeController ctrl;
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Session), static_cast<int>(ctrl.playbackMode()));
    CHECK_FALSE(ctrl.running());

    // Starting from ArrangerView selects Arranger mode.
    ctrl.navigateView(UiViewMode::ArrangerView);
    ctrl.startTransport();
    CHECK_TRUE(ctrl.running());
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Arranger), static_cast<int>(ctrl.playbackMode()));

    // Navigating to SessionView or ClipView while running does NOT change active Arranger playback.
    ctrl.navigateView(UiViewMode::SessionView);
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Arranger), static_cast<int>(ctrl.playbackMode()));
    ctrl.navigateView(UiViewMode::ClipView);
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Arranger), static_cast<int>(ctrl.playbackMode()));

    // Explicit scheduled transition to Session at tick 48 rejects past ticks and commits at 48.
    auto pastErr = ctrl.scheduleTransition(PlaybackDomainMode::Session, *AbsoluteTick::create(10), *AbsoluteTick::create(20));
    CHECK_FALSE(pastErr.has_value());
    CHECK_TRUE(ctrl.scheduleTransition(PlaybackDomainMode::Session, *AbsoluteTick::create(48), *AbsoluteTick::create(20)).has_value());
    CHECK_FALSE(ctrl.commitTransitionIfDue(*AbsoluteTick::create(47)));
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Arranger), static_cast<int>(ctrl.playbackMode()));
    CHECK_TRUE(ctrl.commitTransitionIfDue(*AbsoluteTick::create(48)));
    CHECK_EQUAL(static_cast<int>(PlaybackDomainMode::Session), static_cast<int>(ctrl.playbackMode()));
}

TEST(T028_ArrangerMidiCvMedia, ArrangementValidationAndTimelineSchedulingWithRegionReleases) {
    // Reject overlapping regions on the same track.
    const std::array<ArrangementRegion, 2> badOverlap = {
        ArrangementRegion{*RegionId::create(1), *TrackId::create(1), *ClipId::create(1), *AbsoluteTick::create(0), *TickDuration::create(24)},
        ArrangementRegion{*RegionId::create(2), *TrackId::create(1), *ClipId::create(1), *AbsoluteTick::create(12), *TickDuration::create(24)},
    };
    auto badArr = Arrangement::create(badOverlap);
    CHECK_FALSE(badArr.has_value());
    CHECK_EQUAL(static_cast<int>(ArrangementError::OverlappingRegion), static_cast<int>(badArr.error()));

    // Build a Project with 1 Synth Track containing a clip with a SustainedLoop drone (pitch 60).
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), SustainedLoop{}, Always{}));
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(24), notes);
    const std::vector<ClipDefinition> clips = {SynthClip{clip}};
    const auto track = *Track::create(*TrackId::create(1), TrackKind::Synth, clips);
    const std::vector<Track> tracks = {track};
    const std::array<ClipId, 1> secClips = {*ClipId::create(1)};
    const std::vector<Section> sections = {*Section::create(*SectionId::create(0), 0, secClips)};
    const auto project = *Project::create(tracks, sections);

    // Region 1: [0, 24), Region 2: [24, 48).
    const std::array<ArrangementRegion, 2> regs = {
        ArrangementRegion{*RegionId::create(1), *TrackId::create(1), *ClipId::create(1), *AbsoluteTick::create(0), *TickDuration::create(24)},
        ArrangementRegion{*RegionId::create(2), *TrackId::create(1), *ClipId::create(1), *AbsoluteTick::create(24), *TickDuration::create(24)},
    };
    const auto arr = *Arrangement::create(regs);

    auto events = scheduleArrangementWindow(project, arr, *AbsoluteTick::create(0), *AbsoluteTick::create(50));
    CHECK_TRUE(events.has_value());
    // Expected: On@0 (reg1), Off@24 (reg1 end), On@24 (reg2 start), Off@48 (reg2 end).
    CHECK_EQUAL(4U, events->size());
    CHECK_EQUAL(0U, (*events)[0].event.tick.value());
    CHECK_EQUAL(static_cast<int>(EventKind::On), static_cast<int>((*events)[0].event.kind));
    CHECK_EQUAL(24U, (*events)[1].event.tick.value());
    CHECK_EQUAL(static_cast<int>(EventKind::Off), static_cast<int>((*events)[1].event.kind));
    CHECK_EQUAL(24U, (*events)[2].event.tick.value());
    CHECK_EQUAL(static_cast<int>(EventKind::On), static_cast<int>((*events)[2].event.kind));
    CHECK_EQUAL(48U, (*events)[3].event.tick.value());
    CHECK_EQUAL(static_cast<int>(EventKind::Off), static_cast<int>((*events)[3].event.kind));
}

TEST(T028_ArrangerMidiCvMedia, MidiMpeAndCvGateAdaptersConsumeCoreEventsDeterministically) {
    const EventIdentity id1{*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)};
    const EventIdentity id2{*ActivationId::create(1), *NoteId::create(2), *AbsoluteTick::create(6)};
    const std::array<TrackTimedEvent, 4> events = {
        TrackTimedEvent{*TrackId::create(1), *ClipId::create(1), std::nullopt,
                        TimedEvent{*AbsoluteTick::create(0), EventKind::On, id1, *Pitch::create(36), *Velocity::create(100)}},
        TrackTimedEvent{*TrackId::create(1), *ClipId::create(1), std::nullopt,
                        TimedEvent{*AbsoluteTick::create(6), EventKind::On, id2, *Pitch::create(48), *Velocity::create(90)}},
        TrackTimedEvent{*TrackId::create(1), *ClipId::create(1), std::nullopt,
                        TimedEvent{*AbsoluteTick::create(12), EventKind::Off, id2, *Pitch::create(48), *Velocity::create(90)}},
        TrackTimedEvent{*TrackId::create(1), *ClipId::create(1), std::nullopt,
                        TimedEvent{*AbsoluteTick::create(18), EventKind::Off, id1, *Pitch::create(36), *Velocity::create(100)}},
    };

    // MPE zone: master ch 1, member channels 2..4.
    auto mpe = *MidiMpeAdapter::createMpe(MpeZoneConfig{*MidiChannel::create(1), *MidiChannel::create(2), *MidiChannel::create(4)});
    std::vector<TimedMidiMessage> midiOut;
    CHECK_TRUE(mpe.consumeEvents(events, midiOut).has_value());
    CHECK_EQUAL(4U, midiOut.size());
    CHECK_EQUAL(2U, midiOut[0].channel); // id1 allocated ch 2
    CHECK_EQUAL(3U, midiOut[1].channel); // id2 allocated ch 3
    CHECK_EQUAL(3U, midiOut[2].channel); // id2 released on ch 3
    CHECK_EQUAL(2U, midiOut[3].channel); // id1 released on ch 2
    CHECK_EQUAL(0U, mpe.activeMpeVoiceCount());

    // 24-PPQN MIDI Clock over 1 quarter note (24 ticks at 24 TPQN) emits 24 pulses.
    std::vector<TimedMidiMessage> clocks;
    CHECK_TRUE(MidiMpeAdapter::emitClockPulses(*AbsoluteTick::create(0), *AbsoluteTick::create(24),
                                               *TicksPerQuarter::create(24), clocks).has_value());
    CHECK_EQUAL(24U, clocks.size());
    CHECK_EQUAL(static_cast<int>(MidiMessageKind::ClockPulse), static_cast<int>(clocks[0].kind));

    // CV/Gate 1V/Oct (C1=24 -> 0mV, C2=36 -> 1000mV, C3=48 -> 2000mV) with last-note priority legato return.
    auto cv = *CvGateAdapter::create(1, CvCalibration{1000, 24, 0, 10000});
    std::vector<CvGateEvent> cvOut;
    CHECK_TRUE(cv.consumeEvents(events, cvOut).has_value());
    CHECK_EQUAL(4U, cvOut.size());
    CHECK_TRUE(cvOut[0].gateHigh);
    CHECK_EQUAL(1000, cvOut[0].pitchMillivolts); // C2 = 1.0V
    CHECK_TRUE(cvOut[1].gateHigh);
    CHECK_EQUAL(2000, cvOut[1].pitchMillivolts); // C3 = 2.0V
    CHECK_TRUE(cvOut[2].gateHigh);
    CHECK_EQUAL(1000, cvOut[2].pitchMillivolts); // Legato return to C2
    CHECK_FALSE(cvOut[3].gateHigh);              // Gate low when stack empty
}

TEST(T028_ArrangerMidiCvMedia, AudioClipRegionSeparatesAuthoredMetadataFromCachedMedia) {
    InMemoryMediaAdapter media;
    const auto assetId = *AssetId::create(42);
    CHECK_TRUE(media.beginCapture(assetId, *SampleRate::create(44100)).has_value());
    const std::array<float, 4> captured = {0.25f, 0.5f, -0.5f, -0.25f};
    CHECK_EQUAL(4U, *media.appendMonoFrames(captured));
    const auto meta = *media.finishCapture();
    CHECK_EQUAL(4U, meta.totalFrames.value());

    // Valid authored region referencing assetId without owning samples.
    auto region = AudioClipRegion::create(
        *ClipId::create(7), meta, *SampleFrame::create(1), *SampleFrame::create(2), true, false);
    CHECK_TRUE(region.has_value());
    CHECK_EQUAL(42U, region->assetId().value());

    // Out-of-bounds trim rejected atomically.
    auto badRegion = AudioClipRegion::create(
        *ClipId::create(8), meta, *SampleFrame::create(3), *SampleFrame::create(2), true, false);
    CHECK_FALSE(badRegion.has_value());
    CHECK_EQUAL(static_cast<int>(MediaError::TrimOutOfBounds), static_cast<int>(badRegion.error()));

    // Read trimmed frames via pure SampleFrameReader interface.
    std::array<float, 2> readBuf{};
    auto readCount = media.readMonoFrames(region->assetId(), region->trimStart(), readBuf);
    CHECK_TRUE(readCount.has_value());
    CHECK_EQUAL(2U, *readCount);
    DOUBLES_EQUAL(0.5, readBuf[0], 1e-6);
    DOUBLES_EQUAL(-0.5, readBuf[1], 1e-6);
}
