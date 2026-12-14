// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "arranger.hpp"
#include "project.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

namespace deluge::adapters::platform {

// Official 4.1.4 Gold-Knob real-time parameter automation targets.
enum class AutomationParam : std::uint8_t {
    LpfCutoff = 0,
    LpfResonance = 1,
    HpfCutoff = 2,
    DelaySend = 3,
    ReverbSend = 4,
    SidechainSend = 5,
    Pan = 6,
    Gain = 7,
    FmMod1Index = 8,
    FmMod2Index = 9,
    HpfResonance = 10
};

struct AutomationPoint final {
    std::uint32_t tickModLoop{0};
    AutomationParam param{AutomationParam::LpfCutoff};
    float value01{0.5f};
    bool valid{false};
};

struct ImportedMotionNode final {
    std::uint32_t tick{0};
    AutomationParam param{AutomationParam::LpfCutoff};
    float value01{0.5f};
    bool interpolated{false};
    std::int32_t rawValue{0};
};

// Fixed-capacity live gold-knob lane + pre-allocated Official XML motion lane (0 RT allocations).
class RtAutomationLane final {
public:
    static constexpr std::size_t kMaxPoints = 64;

    void recordPoint(std::uint32_t tickModLoop, AutomationParam param, float value01) noexcept;
    void loadImportedNodes(std::vector<ImportedMotionNode> nodes);
    [[nodiscard]] std::optional<float> sampleAtTick(
        std::uint32_t tickModLoop, AutomationParam param, std::uint32_t loopLength = 0u) const noexcept;
    [[nodiscard]] std::optional<std::int32_t> sampleRawAtTick(
        std::uint32_t tickModLoop, AutomationParam param, std::uint32_t loopLength = 0u) const noexcept;
    void clearParam(AutomationParam param) noexcept;
    void clearAll() noexcept;
    [[nodiscard]] std::size_t count() const noexcept { return count_ + imported_.size(); }

private:
    std::array<AutomationPoint, kMaxPoints> points_{};
    std::vector<ImportedMotionNode> imported_{};
    std::size_t count_{0};
    std::size_t overwriteCursor_{0};
};

enum class ArrangerRecordError {
    NotRecording,
    InvalidTickOrder,
    NoRegionsRecorded,
    DomainRejected
};

// Official 4.1.4 Session -> Arranger live performance recorder (non-RT main loop).
// Captures section launches as strictly non-overlapping domain core::ArrangementRegion spans.
class SessionToArrangerRecorder final {
public:
    void start(core::AbsoluteTick startTick, core::SectionId initialSection, const core::Project& project);
    std::expected<void, ArrangerRecordError> recordSectionSwitch(
        core::AbsoluteTick switchTick, core::SectionId nextSection, const core::Project& project);
    std::expected<core::Arrangement, ArrangerRecordError> stopAndBuild(core::AbsoluteTick endTick);

    [[nodiscard]] bool recording() const noexcept { return recording_; }
    [[nodiscard]] std::size_t pendingRegionCount() const noexcept { return regions_.size(); }

private:
    struct ActiveSpan final {
        core::TrackId trackId;
        core::ClipId clipId;
        core::AbsoluteTick startTick;
    };

    void flushActiveSpans(core::AbsoluteTick endTick);
    void activateSectionSpans(
        core::AbsoluteTick startTick, core::SectionId sectionId, const core::Project& project);

    bool recording_{false};
    core::AbsoluteTick lastTick_{*core::AbsoluteTick::create(0)};
    std::uint32_t nextRegionId_{1};
    std::vector<ActiveSpan> active_;
    std::vector<core::ArrangementRegion> regions_;
};

} // namespace deluge::adapters::platform
