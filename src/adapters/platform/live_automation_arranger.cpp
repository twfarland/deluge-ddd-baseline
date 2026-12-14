// SPDX-License-Identifier: GPL-3.0-or-later
#include "live_automation_arranger.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::adapters::platform {

void RtAutomationLane::recordPoint(
    std::uint32_t tickModLoop, AutomationParam param, float value01) noexcept {
    if (!std::isfinite(value01)) return;
    const float clamped = std::clamp(value01, 0.0f, 1.0f);
    for (std::size_t i = 0; i < count_; ++i) {
        if (points_[i].valid && points_[i].tickModLoop == tickModLoop && points_[i].param == param) {
            points_[i].value01 = clamped;
            return;
        }
    }
    if (count_ < kMaxPoints) {
        points_[count_++] = AutomationPoint{tickModLoop, param, clamped, true};
        return;
    }
    points_[overwriteCursor_] = AutomationPoint{tickModLoop, param, clamped, true};
    if (++overwriteCursor_ >= kMaxPoints) overwriteCursor_ = 0u;
}

void RtAutomationLane::loadImportedNodes(std::vector<ImportedMotionNode> nodes) {
    std::sort(nodes.begin(), nodes.end(), [](const ImportedMotionNode& a, const ImportedMotionNode& b) {
        if (a.param != b.param) return static_cast<std::uint8_t>(a.param) < static_cast<std::uint8_t>(b.param);
        return a.tick < b.tick;
    });
    imported_ = std::move(nodes);
}

std::optional<float> RtAutomationLane::sampleAtTick(
    std::uint32_t tickModLoop, AutomationParam param, std::uint32_t loopLength) const noexcept {
    // 1. Live recorded gold-knob points take precedence if present for this param.
    bool foundBefore = false;
    std::uint32_t bestBeforeTick = 0u;
    float bestBeforeVal = 0.0f;
    bool foundAny = false;
    std::uint32_t maxTick = 0u;
    float maxTickVal = 0.0f;
    for (std::size_t i = 0; i < count_; ++i) {
        const auto& pt = points_[i];
        if (!pt.valid || pt.param != param) continue;
        if (!foundAny || pt.tickModLoop >= maxTick) { foundAny = true; maxTick = pt.tickModLoop; maxTickVal = pt.value01; }
        if (pt.tickModLoop <= tickModLoop && (!foundBefore || pt.tickModLoop >= bestBeforeTick)) {
            foundBefore = true; bestBeforeTick = pt.tickModLoop; bestBeforeVal = pt.value01;
        }
    }
    if (foundBefore) return bestBeforeVal;
    if (foundAny) return maxTickVal;

    // 2. Imported Official XML motion automation with linear interpolation (AutoParam).
    std::size_t first = imported_.size();
    std::size_t last = imported_.size();
    for (std::size_t i = 0; i < imported_.size(); ++i) {
        if (imported_[i].param == param) {
            if (first == imported_.size()) first = i;
            last = i;
        }
    }
    if (first == imported_.size()) return std::nullopt;
    std::size_t prevIdx = last;
    std::size_t nextIdx = first;
    for (std::size_t i = first; i <= last; ++i) {
        if (imported_[i].tick <= tickModLoop) prevIdx = i;
        else { nextIdx = i; break; }
    }
    const auto& a = imported_[prevIdx];
    const auto& b = imported_[nextIdx];
    // Official auto_param.cpp:747: nextNodeInOurDirection->interpolated controls interpolation toward b.
    if (!b.interpolated || prevIdx == nextIdx || loopLength == 0u) return a.value01;
    const std::uint32_t span = (b.tick > a.tick)
        ? (b.tick - a.tick)
        : (loopLength > a.tick ? (loopLength - a.tick) + b.tick : 1u);
    const std::uint32_t elapsed = (tickModLoop >= a.tick)
        ? (tickModLoop - a.tick)
        : (loopLength > a.tick ? (loopLength - a.tick) + tickModLoop : 0u);
    const float t = std::clamp(static_cast<float>(elapsed) / static_cast<float>(std::max<std::uint32_t>(1u, span)), 0.0f, 1.0f);
    return a.value01 + (b.value01 - a.value01) * t;
}

std::optional<std::int32_t> RtAutomationLane::sampleRawAtTick(
    std::uint32_t tickModLoop, AutomationParam param, std::uint32_t loopLength) const noexcept {
    std::size_t first = imported_.size();
    std::size_t last = imported_.size();
    for (std::size_t i = 0; i < imported_.size(); ++i) {
        if (imported_[i].param == param) {
            if (first == imported_.size()) first = i;
            last = i;
        }
    }
    if (first == imported_.size()) return std::nullopt;
    std::size_t prevIdx = last;
    std::size_t nextIdx = first;
    for (std::size_t i = first; i <= last; ++i) {
        if (imported_[i].tick <= tickModLoop) prevIdx = i;
        else { nextIdx = i; break; }
    }
    const auto& a = imported_[prevIdx];
    const auto& b = imported_[nextIdx];
    if (!b.interpolated || prevIdx == nextIdx || loopLength == 0u) return a.rawValue;
    const std::uint32_t span = (b.tick > a.tick)
        ? (b.tick - a.tick)
        : (loopLength > a.tick ? (loopLength - a.tick) + b.tick : 1u);
    const std::uint32_t elapsed = (tickModLoop >= a.tick)
        ? (tickModLoop - a.tick)
        : (loopLength > a.tick ? (loopLength - a.tick) + tickModLoop : 0u);
    const double t = std::clamp(static_cast<double>(elapsed) / static_cast<double>(std::max<std::uint32_t>(1u, span)), 0.0, 1.0);
    const double val = static_cast<double>(a.rawValue) +
                       (static_cast<double>(b.rawValue) - static_cast<double>(a.rawValue)) * t;
    return static_cast<std::int32_t>(std::clamp(val, -2147483648.0, 2147483647.0));
}

void RtAutomationLane::clearParam(AutomationParam param) noexcept {
    std::size_t dst = 0u;
    for (std::size_t i = 0; i < count_; ++i) {
        if (points_[i].valid && points_[i].param != param) points_[dst++] = points_[i];
    }
    for (std::size_t i = dst; i < count_; ++i) points_[i] = AutomationPoint{};
    count_ = dst;
    if (overwriteCursor_ >= kMaxPoints) overwriteCursor_ = 0u;
    std::erase_if(imported_, [&](const ImportedMotionNode& n) { return n.param == param; });
}

void RtAutomationLane::clearAll() noexcept {
    for (auto& p : points_) p = AutomationPoint{};
    imported_.clear();
    count_ = 0u;
    overwriteCursor_ = 0u;
}

void SessionToArrangerRecorder::flushActiveSpans(core::AbsoluteTick endTick) {
    for (const auto& sp : active_) {
        if (endTick.value() <= sp.startTick.value()) continue;
        const std::uint64_t diff = endTick.value() - sp.startTick.value();
        const auto capped = static_cast<std::uint32_t>(std::min<std::uint64_t>(diff, UINT32_MAX));
        auto rid = core::RegionId::create(nextRegionId_++);
        auto dur = core::TickDuration::create(capped);
        if (rid && dur) {
            regions_.push_back(core::ArrangementRegion{*rid, sp.trackId, sp.clipId, sp.startTick, *dur});
        }
    }
    active_.clear();
}

void SessionToArrangerRecorder::activateSectionSpans(
    core::AbsoluteTick startTick, core::SectionId sectionId, const core::Project& project) {
    const core::Section* sec = nullptr;
    for (const auto& s : project.sections()) {
        if (s.id() == sectionId) { sec = &s; break; }
    }
    if (!sec) return;
    for (const auto& tr : project.tracks()) {
        for (const auto& cd : tr.clips()) {
            const auto cid = core::clipIdOf(cd);
            const auto& secClips = sec->clipIds();
            if (std::find(secClips.begin(), secClips.end(), cid) != secClips.end()) {
                active_.push_back(ActiveSpan{tr.id(), cid, startTick});
                break;
            }
        }
    }
}

void SessionToArrangerRecorder::start(
    core::AbsoluteTick startTick, core::SectionId initialSection, const core::Project& project) {
    recording_ = true;
    lastTick_ = startTick;
    nextRegionId_ = 1u;
    active_.clear();
    regions_.clear();
    activateSectionSpans(startTick, initialSection, project);
}

std::expected<void, ArrangerRecordError> SessionToArrangerRecorder::recordSectionSwitch(
    core::AbsoluteTick switchTick, core::SectionId nextSection, const core::Project& project) {
    if (!recording_) return std::unexpected(ArrangerRecordError::NotRecording);
    if (switchTick.value() < lastTick_.value()) {
        return std::unexpected(ArrangerRecordError::InvalidTickOrder);
    }
    flushActiveSpans(switchTick);
    lastTick_ = switchTick;
    activateSectionSpans(switchTick, nextSection, project);
    return {};
}

std::expected<core::Arrangement, ArrangerRecordError> SessionToArrangerRecorder::stopAndBuild(
    core::AbsoluteTick endTick) {
    if (!recording_) return std::unexpected(ArrangerRecordError::NotRecording);
    if (endTick.value() < lastTick_.value()) {
        return std::unexpected(ArrangerRecordError::InvalidTickOrder);
    }
    flushActiveSpans(endTick);
    recording_ = false;
    if (regions_.empty()) return std::unexpected(ArrangerRecordError::NoRegionsRecorded);
    auto arr = core::Arrangement::create(regions_);
    if (!arr) return std::unexpected(ArrangerRecordError::DomainRejected);
    return std::move(*arr);
}

} // namespace deluge::adapters::platform
