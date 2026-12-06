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
#include "sd_safety.hpp"
#include "semantic_ui_flows.hpp"
#include "subtractive_engine.hpp"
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

// Narrow storage contract (implemented by SD filesystem on RZ/A1L or in-memory fake on host/QEMU).
class PlatformStorageBackend {
public:
    virtual ~PlatformStorageBackend() = default;
    virtual std::expected<std::string, std::string> readTextFile(std::string_view normalizedPath) const = 0;
    virtual std::expected<void, std::string> writeTextFile(std::string_view normalizedPath, std::string_view content) = 0;
};

// Commands pushed by Main Loop (UI/MIDI/SD) and drained lock-free by Audio ISR.
enum class IsrCommandKind : std::uint8_t {
    LaunchSection = 0,
    SetTrackMute = 1,
    SetStutter = 2,
    StopTransport = 3,
    StartTransport = 4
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

enum class ShellError {
    InitFailed,
    CommandQueueFull,
    SdPolicyViolation,
    StorageFailure,
    PersistenceFailure,
    AudioBlockFailure
};

// Top-level Composition Root wiring Layers 1-3 + SD Sandbox + SPSC Main->Audio ISR handoff.
// Non-RT setup (`create`, `saveSongSandboxed`, `loadSongReadOnly`) may allocate;
// steady-state `processAudioIsrBlock` and `enqueueIsrCommand` perform 0 dynamic heap allocations.
class DelugeApplicationShell final {
public:
    static constexpr std::size_t kHardwareBlockFrames = 128; // RZ/A1L 128-frame @ 44.1 kHz (2.90 ms)

    static std::expected<DelugeApplicationShell, ShellError> create(
        core::Project project,
        std::vector<persistence::ImportedPatchSummary> trackPatches,
        core::SampleRate sampleRate,
        core::BPM bpm,
        core::TicksPerQuarter tpqn,
        SdPathPolicy sdPolicy = *SdPathPolicy::create());

    // Main-loop -> Audio-ISR lock-free enqueue (0 allocations).
    std::expected<void, ShellError> enqueueIsrCommand(IsrCommand cmd) noexcept;

    // Steady-state Audio ISR callback: 0 dynamic heap allocations!
    // Processes `out.left.size()` frames (<= kHardwareBlockFrames) of stereo audio.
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
    std::optional<core::SectionId> activeSection() const noexcept { return scheduler_.activeSection(); }
    const core::Project& project() const noexcept { return project_; }

private:
    DelugeApplicationShell(
        core::Project project,
        std::vector<persistence::ImportedPatchSummary> trackPatches,
        SdPathPolicy sdPolicy,
        core::SampleClock clock,
        core::RtProjectScheduler scheduler,
        audio::SubtractiveVoiceEngine subtractive,
        audio::OriginalFmVoiceEngine fm,
        audio::StereoMasterMixer mixer);

    void drainIsrCommands(std::size_t& tr1Count, std::size_t& tr2Count) noexcept;

    core::Project project_;
    std::vector<persistence::ImportedPatchSummary> trackPatches_;
    SdPathPolicy sdPolicy_;
    core::SampleClock clock_;
    core::RtProjectScheduler scheduler_;
    audio::SubtractiveVoiceEngine subtractive_;
    audio::OriginalFmVoiceEngine fm_;
    audio::StereoMasterMixer mixer_;

    SpscRing<IsrCommand, 64> commandQueue_{};
    AudioIsrStats stats_{};
    core::AbsoluteTick tickCursor_{*core::AbsoluteTick::create(0)};
    core::SampleFrame sampleCursor_{*core::SampleFrame::create(0)};
    // Fractional tick accumulator: ticks = floor(sampleCursor * bpm * tpqn / (60 * sr))
    std::uint64_t ticksPerMinuteNum_{0};
    std::uint64_t samplesPerMinuteDen_{1};
    // Explicit deterministic PRNG state owned by platform shell for probability tickets.
    std::uint32_t rngState_{0x12345678u};

    // Pre-allocated audio-ISR scratch buffers (0 heap allocations during steady state).
    std::vector<core::TrackTimedEvent> schedBuf_;
    std::vector<core::TimedEvent> tr1Ticks_;
    std::vector<core::TimedEvent> tr2Ticks_;
    std::vector<core::SampleEvent> tr1Samples_;
    std::vector<core::SampleEvent> tr2Samples_;
    std::array<float, kHardwareBlockFrames> bus1L_{};
    std::array<float, kHardwareBlockFrames> bus1R_{};
    std::array<float, kHardwareBlockFrames> bus2L_{};
    std::array<float, kHardwareBlockFrames> bus2R_{};
};

} // namespace deluge::adapters::platform
