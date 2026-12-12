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

std::optional<float> RtAutomationLane::sampleAtTick(
    std::uint32_t tickModLoop, AutomationParam param) const noexcept {
    bool foundBefore = false;
    std::uint32_t bestBeforeTick = 0u;
    float bestBeforeVal = 0.0f;

    bool foundAny = false;
    std::uint32_t maxTick = 0u;
    float maxTickVal = 0.0f;

    for (std::size_t i = 0; i < count_; ++i) {
        const auto& pt = points_[i];
        if (!pt.valid || pt.param != param) continue;
        if (!foundAny || pt.tickModLoop >= maxTick) {
            foundAny = true;
            maxTick = pt.tickModLoop;
            maxTickVal = pt.value01;
        }
        if (pt.tickModLoop <= tickModLoop && (!foundBefore || pt.tickModLoop >= bestBeforeTick)) {
            foundBefore = true;
            bestBeforeTick = pt.tickModLoop;
            bestBeforeVal = pt.value01;
        }
    }
    if (foundBefore) return bestBeforeVal;
    if (foundAny) return maxTickVal; // Hold last value across loop wrap.
    return std::nullopt;
}

void RtAutomationLane::clearParam(AutomationParam param) noexcept {
    std::size_t dst = 0u;
    for (std::size_t i = 0; i < count_; ++i) {
        if (points_[i].valid && points_[i].param != param) {
            points_[dst++] = points_[i];
        }
    }
    for (std::size_t i = dst; i < count_; ++i) points_[i] = AutomationPoint{};
    count_ = dst;
    if (overwriteCursor_ >= kMaxPoints) overwriteCursor_ = 0u;
}

void RtAutomationLane::clearAll() noexcept {
    for (auto& p : points_) p = AutomationPoint{};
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
