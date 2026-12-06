// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "cluster_sample_cache.hpp"
#include "fm_wavetable_engine.hpp"
#include "fx_mixer.hpp"
#include "midi_input_adapter.hpp"
#include "official_xml_exporter.hpp"
#include "project.hpp"
#include "rt_step.hpp"
#include "sample_clock.hpp"
#include "sample_looper_engine.hpp"
#include "sd_safety.hpp"
#include "semantic_ui_flows.hpp"
#include "subtractive_engine.hpp"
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
        if (next == tail_.load(std::memory_order_acquire)) {
            return false; // full
        }
        slots_[head] = item;
        head_.store(next, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) {
            return false; // empty
        }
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

// Commands pushed by Main Loop (UI/MIDI/SD) and drained lock-free by Audio ISR.
enum class IsrCommandKind : std::uint8_t {
    LaunchSection = 0,
    SetTrackMute = 1,
    SetStutter = 2,
    StopTransport = 3,
    StartTransport = 4,
    SetTempoBpm = 5,     // targetId = bpm [20..300]
    SetTrackFilter = 6,  // targetId = trackId, paramTick = (res0_1000 << 16) | cutoff0_1000
    AuditionNoteOn = 7,  // targetId = trackId, paramTick = (vel << 8) | pitch
    AuditionNoteOff = 8, // targetId = trackId, paramTick = pitch
    AdjustTrackFx = 9    // targetId = trackId, paramTick = (reverb0_1000 << 16) | delay0_1000
};

struct IsrCommand final {
    IsrCommandKind kind{IsrCommandKind::StopTransport};
    std::uint32_t targetId{0};
    std::uint64_t paramTick{0};
    bool flag{false};
};

struct AudioIsrStats final {
    std::uint64_t blocksProcessed{0};
    std::uint64_t framesRendered{0};
    std::uint64_t commandsApplied{0};
    std::uint64_t eventsScheduled{0};
};

enum class HydratedEngineKind : std::uint8_t {
    Subtractive = 0,
    Fm = 1,
    Wavetable = 2,
    SampleKit = 3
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
// Non-RT setup (`create`, `createFromSongFile`, `saveSongSandboxed`, `loadSongReadOnly`) may allocate;
// steady-state `processAudioIsrBlock` and `enqueueIsrCommand` perform 0 dynamic heap allocations.
class DelugeApplicationShell final {
public:
    static constexpr std::size_t kHardwareBlockFrames = 128; // RZ/A1L 128-frame @ 44.1 kHz (2.90 ms)
    static constexpr std::size_t kMaxHydratedTracks = 16;

    static std::expected<DelugeApplicationShell, ShellError> create(
        core::Project project,
        std::vector<persistence::ImportedPatchSummary> trackPatches,
        core::SampleRate sampleRate,
        core::BPM bpm,
        core::TicksPerQuarter tpqn,
        SdPathPolicy sdPolicy = *SdPathPolicy::create(),
        const PlatformStorageBackend* sampleStorage = nullptr);

    // Non-RT read-only load + full multi-track XML->DSP + WAV sample hydration from SD/storage.
    static std::expected<std::pair<DelugeApplicationShell, SongLoadSummary>, ShellError> createFromSongFile(
        std::string_view requestedSongPath,
        const PlatformStorageBackend& storage,
        core::SampleRate sampleRate = *core::SampleRate::create(44100),
        core::TicksPerQuarter tpqn = *core::TicksPerQuarter::create(24),
        SdPathPolicy sdPolicy = *SdPathPolicy::create());

    // Main-loop -> Audio-ISR lock-free enqueue (0 allocations).
    std::expected<void, ShellError> enqueueIsrCommand(IsrCommand cmd) noexcept;

    // Steady-state Audio ISR callback: 0 dynamic heap allocations!
    // Processes `out.left.size()` frames (<= kHardwareBlockFrames) of stereo audio across all hydrated tracks.
    std::expected<void, ShellError> processAudioIsrBlock(audio::StereoBufferView out) noexcept;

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
    const core::Project& project() const noexcept { return project_; }
    std::size_t hydratedTrackCount() const noexcept { return tracks_.size(); }
    std::optional<HydratedEngineKind> hydratedEngineKind(std::size_t trackIndex) const noexcept;
    std::optional<core::TrackId> trackIdAt(std::size_t trackIndex) const noexcept;
    bool isTrackMuted(std::size_t trackIndex) const noexcept;
    float trackCutoffNormalized(std::size_t trackIndex) const noexcept;
    float trackResonanceNormalized(std::size_t trackIndex) const noexcept;
    std::size_t wavSamplesLoadedCount() const noexcept { return wavSamplesLoaded_; }
    std::size_t synthFallbackSamplesCount() const noexcept { return synthFallbackSamples_; }

private:
    using TrackEngineVariant = std::variant<
        audio::SubtractiveVoiceEngine,
        audio::OriginalFmVoiceEngine,
        audio::WavetableVoiceEngine,
        audio::SampleVoiceEngine>;

    struct HydratedTrackSlot final {
        core::TrackId trackId{*core::TrackId::create(1)};
        HydratedEngineKind kind{HydratedEngineKind::Subtractive};
        TrackEngineVariant engine;
        float gain{0.55f};
        float pan{0.0f};
        float delaySend{0.12f};
        float reverbSend{0.18f};
        float liveCutoff{0.72f};
        float liveResonance{0.18f};
        bool muted{false};
        std::vector<core::TimedEvent> tickEvents;
        std::vector<core::SampleEvent> sampleEvents;
        std::size_t tickCount{0};
        std::array<float, kHardwareBlockFrames> busL{};
        std::array<float, kHardwareBlockFrames> busR{};
    };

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

    void recomputeClockRatio() noexcept;
    void routeEventToTrack(const core::TrackTimedEvent& tev) noexcept;
    void applyAuditionCommand(const IsrCommand& cmd, bool isNoteOn) noexcept;
    void applyTrackParamCommand(const IsrCommand& cmd) noexcept;
    void drainIsrCommands() noexcept;
    static std::expected<HydratedTrackSlot, ShellError> hydrateTrackSlot(
        const core::Track& tr,
        const persistence::ImportedPatchSummary& patch,
        std::size_t trackIndex,
        std::size_t totalTracks,
        float busGainScale,
        std::span<const float> builtInWt,
        core::SampleRate sampleRate,
        core::SampleFrame originFrame,
        const SdPathPolicy& sdPolicy,
        const PlatformStorageBackend* sampleStorage,
        media::ClusterSampleCache& cache,
        std::uint32_t& nextAssetId,
        std::size_t& wavLoaded,
        std::size_t& fallbackLoaded,
        const core::TimedEvent& dummyTick,
        const core::SampleEvent& dummySample);
    bool renderTrackSlot(
        HydratedTrackSlot& slot,
        core::SampleFrame beginFrame,
        core::SampleFrame endFrame,
        std::size_t frameCount) noexcept;

    core::Project project_;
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
    AudioIsrStats stats_{};
    core::AbsoluteTick tickCursor_{*core::AbsoluteTick::create(0)};
    core::SampleFrame sampleCursor_{*core::SampleFrame::create(0)};
    // Fractional tick accumulator: ticks = floor(sampleCursor * bpm * tpqn / (60 * sr))
    std::uint64_t ticksPerMinuteNum_{0};
    std::uint64_t samplesPerMinuteDen_{1};
    // Explicit deterministic PRNG state owned by platform shell for probability tickets.
    std::uint32_t rngState_{0x12345678u};

    // Pre-allocated audio-ISR scheduler scratch (0 heap allocations during steady state).
    std::vector<core::TrackTimedEvent> schedBuf_;
};

} // namespace deluge::adapters::platform
