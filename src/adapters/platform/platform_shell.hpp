// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "cluster_sample_cache.hpp"
#include "fx_mixer.hpp"
#include "live_automation_arranger.hpp"
#include "midi_input_adapter.hpp"
#include "official_xml_exporter.hpp"
#include "project.hpp"
#include "project_editor.hpp"
#include "resample_recorder.hpp"
#include "rt_step.hpp"
#include "sample_clock.hpp"
#include "sd_safety.hpp"
#include "semantic_ui_flows.hpp"
#include "song_hydrator.hpp"
#include "wav_codec.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace deluge::adapters::platform {

// Lock-free single-producer / single-consumer ring buffer (zero dynamic allocation).
template <typename T, std::size_t CapacityPow2>
class SpscRing final {
    static_assert((CapacityPow2 & (CapacityPow2 - 1u)) == 0u && CapacityPow2 >= 2u,
                  "CapacityPow2 must be a power of 2 >= 2");
public:
    SpscRing() = default;
    // Non-concurrent move (used only during non-RT composition root construction).
    SpscRing(SpscRing&& other) noexcept
        : slots_(std::move(other.slots_)),
          head_(other.head_.load(std::memory_order_relaxed)),
          tail_(other.tail_.load(std::memory_order_relaxed)) {}
    SpscRing& operator=(SpscRing&& other) noexcept {
        if (this != &other) {
            slots_ = std::move(other.slots_);
            head_.store(other.head_.load(std::memory_order_relaxed), std::memory_order_relaxed);
            tail_.store(other.tail_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        return *this;
    }
    SpscRing(const SpscRing&) = delete;
    SpscRing& operator=(const SpscRing&) = delete;

    bool push(const T& item) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1u) & kMask;
        if (next == tail_.load(std::memory_order_acquire)) return false;
        slots_[head] = item;
        head_.store(next, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        out = slots_[tail];
        tail_.store((tail + 1u) & kMask, std::memory_order_release);
        return true;
    }

    std::size_t approxSize() const noexcept {
        const std::size_t h = head_.load(std::memory_order_acquire);
        const std::size_t t = tail_.load(std::memory_order_acquire);
        return (h - t) & kMask;
    }

private:
    static constexpr std::size_t kMask = CapacityPow2 - 1u;
    std::array<T, CapacityPow2> slots_{};
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
};

// Narrow storage contract (implemented by SD filesystem on RZ/A1L or host/memory backend on PC).
class PlatformStorageBackend {
public:
    virtual ~PlatformStorageBackend() = default;
    virtual std::expected<std::string, std::string> readTextFile(std::string_view normalizedPath) const = 0;
    virtual std::expected<void, std::string> writeTextFile(std::string_view normalizedPath, std::string_view content) = 0;

    virtual std::expected<std::vector<std::uint8_t>, std::string> readBinaryFile(std::string_view normalizedPath) const {
        (void)normalizedPath;
        return std::unexpected("binary read not implemented");
    }
    virtual std::expected<void, std::string> writeBinaryFile(
        std::string_view normalizedPath, std::span<const std::uint8_t> bytes) {
        (void)normalizedPath;
        (void)bytes;
        return std::unexpected("binary write not implemented");
    }
};

// Strongly-typed Main-Loop -> Audio-ISR commands (trivially copyable sum type; zero bit-packing).
struct LaunchSectionCmd final {
    std::uint32_t sectionId{0};
    std::uint64_t targetTick{0};
};
struct SetTrackMuteCmd final {
    std::uint32_t trackId{0};
    bool muted{false};
};
struct SetStutterCmd final {
    bool engage{false};
    std::size_t loopFrames{64};
};
struct StopTransportCmd final {};
struct StartTransportCmd final {
    std::optional<std::uint32_t> sectionId{};
};
struct SetTempoBpmCmd final {
    std::uint16_t bpm{120};
};
struct SetTrackFilterCmd final {
    std::uint32_t trackId{0};
    float cutoffNormalized{0.72f};
    float resonanceNormalized{0.18f};
};
struct AdjustTrackFxCmd final {
    std::uint32_t trackId{0};
    float delaySend{0.12f};
    float reverbSend{0.18f};
};
struct AuditionNoteOnCmd final {
    std::uint32_t trackId{0};
    std::uint8_t pitch{60};
    std::uint8_t velocity{100};
};
struct AuditionNoteOffCmd final {
    std::uint32_t trackId{0};
    std::uint8_t pitch{60};
};
struct ReleaseAllAuditionCmd final {};
struct SetTrackDualFilterCmd final {
    std::uint32_t trackId{0};
    float lpfCutoff{0.72f};
    float lpfResonance{0.18f};
    float hpfCutoff{0.0f};
    float hpfResonance{0.0f};
};
struct SetTrackSynthParamsCmd final {
    std::uint32_t trackId{0};
    std::uint8_t unisonNum{1};
    float ringModMix{0.0f};
    float portamentoSeconds{0.0f};
};
struct SetTrackSidechainCmd final {
    std::uint32_t trackId{0};
    float sidechainSend{0.0f};
};
struct SetTrackArpCmd final {
    std::uint32_t trackId{0};
    core::ArpConfig config{};
};
struct SetSwingCmd final {
    std::int8_t amount{0};
    std::uint32_t intervalTicks{6};
};
struct SetMetronomeCmd final {
    bool enabled{false};
};
struct SetTrackSoloCmd final {
    std::uint32_t trackId{0};
    bool solo{false};
};
struct SetInputMonitorCmd final {
    float gain{0.0f}; // [0.0, 1.0] live SSI0 RX stereo monitoring level
};
struct SetResampleArmCmd final {
    bool armed{false};
};
struct SetFxRackCmd final {
    audio::DelayMode delayMode{audio::DelayMode::PingPong};
    std::size_t delayFrames{441};
    float delayFeedback{0.3f};
    float reverbRoomSize{0.6f};
    float reverbDamping{0.4f};
    audio::ModFxMode modFxMode{audio::ModFxMode::Off};
    float modFxRateHz{0.8f};
    float modFxDepth{0.5f};
};
struct SetKitAffectEntireCmd final {
    std::uint32_t trackId{0};
    bool affectEntire{false};
};
struct RecordAutomationCmd final {
    std::uint32_t trackId{0};
    std::uint32_t tickModLoop{0};
    AutomationParam param{AutomationParam::LpfCutoff};
    float value01{0.5f};
};

// Audio-ISR -> Main-Loop lock-free external MIDI / CV-Gate output event (0 allocs).
struct ExternalOutputEvent final {
    enum class Kind : std::uint8_t { MidiNoteOn, MidiNoteOff, CvGateOn, CvGateOff };
    Kind kind{Kind::MidiNoteOn};
    std::uint8_t channel{1};   // MIDI 1..16 or CV 1..2
    std::uint8_t pitch{60};
    std::uint8_t velocity{100};
};

using IsrCommand = std::variant<
    LaunchSectionCmd,
    SetTrackMuteCmd,
    SetStutterCmd,
    StopTransportCmd,
    StartTransportCmd,
    SetTempoBpmCmd,
    SetTrackFilterCmd,
    SetTrackDualFilterCmd,
    SetTrackSynthParamsCmd,
    SetTrackSidechainCmd,
    SetTrackArpCmd,
    SetSwingCmd,
    SetMetronomeCmd,
    SetTrackSoloCmd,
    SetInputMonitorCmd,
    SetResampleArmCmd,
    SetFxRackCmd,
    SetKitAffectEntireCmd,
    RecordAutomationCmd,
    AdjustTrackFxCmd,
    AuditionNoteOnCmd,
    AuditionNoteOffCmd,
    ReleaseAllAuditionCmd>;

struct AudioIsrStats final {
    std::uint64_t blocksProcessed{0};
    std::uint64_t framesRendered{0};
    std::uint64_t commandsApplied{0};
    std::uint64_t eventsScheduled{0};
};

struct SongLoadSummary final {
    std::string firmwareVersion;
    std::uint16_t bpm{120};
    std::size_t hydratedTracks{0};
    std::size_t wavSamplesLoaded{0};
    std::size_t synthFallbackSamples{0};
    std::vector<persistence::ImportDiagnostic> diagnostics;
};

enum class ShellError {
    InitFailed,
    CommandQueueFull,
    SdPolicyViolation,
    StorageFailure,
    PersistenceFailure,
    AudioBlockFailure
};

// Top-level Composition Root wiring Layers 1-3 + Multi-Track XML->DSP Hydration +
// SD Sandbox + SPSC Main->Audio ISR handoff.
// Steady-state `processAudioIsrBlock` and `enqueueIsrCommand` perform 0 dynamic heap allocations.
class DelugeApplicationShell final {
public:
    static constexpr std::size_t kHardwareBlockFrames = HydratedTrackSlot::kHardwareBlockFrames;
    static constexpr std::size_t kMaxHydratedTracks = 16;

    static std::expected<DelugeApplicationShell, ShellError> create(
        core::Project project,
        std::vector<persistence::ImportedPatchSummary> trackPatches,
        core::SampleRate sampleRate,
        core::BPM bpm,
        core::TicksPerQuarter tpqn,
        SdPathPolicy sdPolicy = *SdPathPolicy::create(),
        const PlatformStorageBackend* sampleStorage = nullptr);

    static std::expected<std::pair<DelugeApplicationShell, SongLoadSummary>, ShellError> createFromSongFile(
        std::string_view requestedSongPath,
        const PlatformStorageBackend& storage,
        core::SampleRate sampleRate = *core::SampleRate::create(44100),
        core::TicksPerQuarter tpqn = *core::TicksPerQuarter::create(24),
        SdPathPolicy sdPolicy = *SdPathPolicy::create());

    void applySongMeta(const persistence::ImportedSongMeta& meta) noexcept;
    void applyInitialPlayingClips(std::span<const core::ClipId> playingClips) noexcept;

    // Main-loop -> Audio-ISR lock-free enqueue (0 allocations).
    std::expected<void, ShellError> enqueueIsrCommand(IsrCommand cmd) noexcept;

    // Steady-state Audio ISR callback: 0 dynamic heap allocations!
    std::expected<void, ShellError> processAudioIsrBlock(audio::StereoBufferView out) noexcept;
    std::expected<void, ShellError> processAudioIsrBlockWithInput(
        audio::StereoBufferView inputIn, audio::StereoBufferView out) noexcept;

    // Non-RT live clip editing (Official Ch 3 & Ch 7) backed by reversible LiveProjectEditor.
    std::expected<bool, LiveEditError> toggleClipStepLive(
        std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, std::uint8_t velocity = 100u);
    std::expected<void, LiveEditError> editStepNoteParamsLive(
        std::size_t trackIndex, std::uint8_t stepCol16, std::int32_t midiPitch, const StepParamEdit& edit);
    std::expected<void, LiveEditError> undoLiveEdit();
    std::expected<void, LiveEditError> redoLiveEdit();
    std::expected<core::ClipId, LiveEditError> cloneTrackClipLive(std::size_t trackIndex);

    // Non-RT flush of captured stereo resample buffer into /DELUGE_DDD/SAMPLES/RESAMPLE/...
    std::expected<std::string, ResampleError> flushResampleWav(
        std::string_view fileName, PlatformStorageBackend& storage) const;

    // Main-loop SD-safe save: ALWAYS redirects through SdPathPolicy into /DELUGE_DDD/...
    std::expected<std::string, ShellError> saveSongSandboxed(
        std::string_view requestedPath,
        PlatformStorageBackend& storage) const;

    // Main-loop SD read-only load (allows reading user /SONGS/... without modifying them).
    std::expected<persistence::ImportedSong, ShellError> loadSongReadOnly(
        std::string_view requestedPath,
        const PlatformStorageBackend& storage) const;

    const SdPathPolicy& sdPolicy() const noexcept { return sdPolicy_; }
    const AudioIsrStats& isrStats() const noexcept { return stats_; }
    core::AbsoluteTick transportTick() const noexcept { return tickCursor_; }
    core::SampleFrame sampleCursor() const noexcept { return sampleCursor_; }
    bool transportPlaying() const noexcept { return scheduler_.playing(); }
    std::uint16_t currentBpm() const noexcept { return clock_.bpm.value(); }
    std::optional<core::SectionId> activeSection() const noexcept { return scheduler_.activeSection(); }
    const core::Project& project() const noexcept { return editor_.project(); }
    std::size_t hydratedTrackCount() const noexcept { return tracks_.size(); }
    std::optional<HydratedEngineKind> hydratedEngineKind(std::size_t trackIndex) const noexcept;
    std::optional<core::TrackId> trackIdAt(std::size_t trackIndex) const noexcept;
    bool isTrackMuted(std::size_t trackIndex) const noexcept;
    bool isTrackSoloed(std::size_t trackIndex) const noexcept;
    bool isTrackAffectEntire(std::size_t trackIndex) const noexcept;
    std::size_t trackAutomationCount(std::size_t trackIndex) const noexcept;
    float inputMonitorGain() const noexcept { return inputMonitorGain_; }
    bool resampleArmed() const noexcept { return resampler_.armed(); }
    std::size_t resampleRecordedFrames() const noexcept { return resampler_.recordedFrames(); }
    std::size_t undoDepth() const noexcept { return editor_.undoDepth(); }
    std::size_t redoDepth() const noexcept { return editor_.redoDepth(); }
    std::uint16_t trackStepMask16(std::size_t trackIndex) const noexcept;
    float trackCutoffNormalized(std::size_t trackIndex) const noexcept;
    float trackResonanceNormalized(std::size_t trackIndex) const noexcept;
    float trackHpfCutoffNormalized(std::size_t trackIndex) const noexcept;
    float trackSidechainSend(std::size_t trackIndex) const noexcept;
    core::ArpConfig trackArpConfig(std::size_t trackIndex) const noexcept;
    std::int8_t swingAmount() const noexcept { return swing_.amount; }
    bool metronomeEnabled() const noexcept { return mixer_.metronomeFx().enabled(); }
    bool popExternalOutput(ExternalOutputEvent& out) noexcept { return externalOutQueue_.pop(out); }
    std::size_t activeAuditionCount(std::size_t trackIndex) const noexcept;
    std::size_t wavSamplesLoadedCount() const noexcept { return wavSamplesLoaded_; }
    std::size_t synthFallbackSamplesCount() const noexcept { return synthFallbackSamples_; }

private:
    DelugeApplicationShell(
        core::Project project,
        std::vector<persistence::ImportedPatchSummary> trackPatches,
        SdPathPolicy sdPolicy,
        core::SampleClock clock,
        core::RtProjectScheduler scheduler,
        media::ClusterSampleCache sampleCache,
        std::vector<HydratedTrackSlot> tracks,
        audio::StereoMasterMixer mixer,
        std::size_t wavSamplesLoaded,
        std::size_t synthFallbackSamples);

    void routeEventToTrack(const core::TrackTimedEvent& tev) noexcept;
    HydratedTrackSlot* findTrackSlot(std::uint32_t trackId) noexcept;
    void applyTrackSynthParams(const SetTrackSynthParamsCmd& c) noexcept;
    void applyTrackMuteCmd(const SetTrackMuteCmd& c) noexcept;
    void applyTrackSoloCmd(const SetTrackSoloCmd& c) noexcept;
    void syncEffectiveTrackMutes() noexcept;
    void applyFxRackCmd(const SetFxRackCmd& c) noexcept;
    void applyKitAffectEntireCmd(const SetKitAffectEntireCmd& c) noexcept;
    void applyRecordAutomationCmd(const RecordAutomationCmd& c) noexcept;
    void applyAutomationPlayback(core::AbsoluteTick tick) noexcept;
    bool syncProjectToScheduler();
    void applyTrackFilterCmd(std::uint32_t trackId, float lpfCut, float lpfRes, float hpfCut, float hpfRes, bool dual) noexcept;
    bool advanceSchedulerBlock(core::AbsoluteTick blockStartTick, core::AbsoluteTick endTick) noexcept;
    void emitAuditionOff(HydratedTrackSlot& slot, ActiveAudition& entry) noexcept;
    void releaseTrackAuditions(HydratedTrackSlot& slot) noexcept;
    void releaseAllAuditions() noexcept;
    void applyAudition(std::uint32_t trackId, std::uint8_t pitch, std::uint8_t velocity, bool isNoteOn) noexcept;
    void applyIsrCommand(const IsrCommand& cmd) noexcept;
    void drainIsrCommands() noexcept;
    bool renderTrackSlot(
        HydratedTrackSlot& slot,
        core::SampleFrame beginFrame,
        core::SampleFrame endFrame,
        std::size_t frameCount) noexcept;

    LiveProjectEditor editor_;
    StereoResampleRecorder resampler_;
    float inputMonitorGain_{0.0f};
    std::vector<persistence::ImportedPatchSummary> trackPatches_;
    SdPathPolicy sdPolicy_;
    core::SampleClock clock_;
    core::RtProjectScheduler scheduler_;
    media::ClusterSampleCache sampleCache_;
    std::vector<HydratedTrackSlot> tracks_;
    audio::StereoMasterMixer mixer_;
    std::size_t wavSamplesLoaded_{0};
    std::size_t synthFallbackSamples_{0};

    SpscRing<IsrCommand, 64> commandQueue_{};
    SpscRing<ExternalOutputEvent, 64> externalOutQueue_{};
    core::SwingSpec swing_{};
    std::uint64_t lastBeatIndex_{UINT64_MAX};
    AudioIsrStats stats_{};
    core::AbsoluteTick tickCursor_{*core::AbsoluteTick::create(0)};
    core::SampleFrame sampleCursor_{*core::SampleFrame::create(0)};
    std::uint64_t samplesPerMinuteDen_{1};
    std::uint64_t tickPhaseNum_{0};
    std::uint64_t nextAuditionActivation_{0x70000000ULL};
    std::uint32_t rngState_{0x12345678u};
    std::vector<core::TrackTimedEvent> schedBuf_;
};

} // namespace deluge::adapters::platform
