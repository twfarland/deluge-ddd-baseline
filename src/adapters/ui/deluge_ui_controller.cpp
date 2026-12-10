// SPDX-License-Identifier: GPL-3.0-or-later
#include "deluge_ui_controller.hpp"
#include <algorithm>

namespace deluge::adapters::ui {

void DelugeUiController::cycleViewMode() noexcept {
    const auto next = (static_cast<std::uint8_t>(viewMode_) + 1u) % 4u;
    viewMode_ = static_cast<OfficialViewMode>(next);
}

void DelugeUiController::cycleGoldBank() noexcept {
    const auto count = static_cast<std::uint8_t>(GoldKnobBank::Count);
    goldBank_ = static_cast<GoldKnobBank>((static_cast<std::uint8_t>(goldBank_) + 1u) % count);
}

void DelugeUiController::setSelectedTrack(std::uint8_t idx, std::uint8_t trackCount) noexcept {
    if (trackCount == 0u) {
        selectedTrack_ = 0u;
        return;
    }
    selectedTrack_ = std::min<std::uint8_t>(idx, static_cast<std::uint8_t>(trackCount - 1u));
}

void DelugeUiController::scrollY(int delta) noexcept {
    yScrollRows_ = std::clamp<std::int32_t>(yScrollRows_ + delta, -24, 36);
}

HardwareUiAction DelugeUiController::handlePad(
    PicPadCoord pad, bool isPress, std::uint8_t trackCount, bool selectedTrackIsKit) noexcept {
    if (pad.x == 16u) {
        if (isPress && pad.y < trackCount) return UiToggleTrackMute{pad.y};
        return UiNoOp{};
    }
    if (pad.x == 17u) {
        if (isPress && pad.y < 12u) return UiLaunchSection{pad.y};
        return UiNoOp{};
    }
    if (viewMode_ == OfficialViewMode::KeyboardView) {
        const std::int32_t pitch = core::keyboardPadToMidiPitch(pad.x, pad.y, 48, 5u, scale_);
        return UiAuditionPad{selectedTrack_, pitch, isPress};
    }
    if (viewMode_ == OfficialViewMode::ClipView) {
        if (!isPress) return UiNoOp{};
        const std::int32_t pitch = selectedTrackIsKit
            ? static_cast<std::int32_t>(36 + pad.y)
            : core::clipRowToMidiPitch(static_cast<std::int32_t>(pad.y) + yScrollRows_, 48, scale_);
        return UiToggleStep{selectedTrack_, pad.x, pitch};
    }
    if (pad.y < trackCount) {
        selectedTrack_ = pad.y;
        const std::int32_t pitch = selectedTrackIsKit
            ? static_cast<std::int32_t>(36 + (pad.x & 7u))
            : core::clipRowToMidiPitch(static_cast<std::int32_t>(pad.x), 48, scale_);
        return UiAuditionPad{pad.y, pitch, isPress};
    }
    return UiNoOp{};
}

void DelugeUiController::renderPadGridForView(
    PadGridRgbFrame& frame, const MultiViewGridContext& ctx) noexcept {
    if (ctx.view == OfficialViewMode::SongView || ctx.view == OfficialViewMode::ArrangerView) {
        PadGridSessionSnapshot snap{};
        snap.trackCount = ctx.trackCount;
        snap.selectedTrack = ctx.selectedTrack;
        snap.activeSection = ctx.activeSection;
        snap.playheadCol = ctx.playheadCol;
        snap.playing = ctx.playing;
        snap.browserOpen = ctx.browserOpen;
        snap.trackMuted = ctx.trackMuted;
        snap.trackIsKit = ctx.trackIsKit;
        snap.activeStepMask = ctx.activeStepMask;
        renderPadGridSession(frame, snap);
        return;
    }

    frame.clear();
    if (ctx.view == OfficialViewMode::KeyboardView) {
        for (std::size_t y = 0; y < PadGridRgbFrame::kRows; ++y) {
            for (std::size_t x = 0; x < 16u; ++x) {
                const std::int32_t p = core::keyboardPadToMidiPitch(
                    static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), ctx.baseKeyboardNote, 5u, ctx.scale);
                const bool isRoot = ((p - static_cast<std::int32_t>(ctx.scale.rootNote % 12u)) % 12 + 12) % 12 == 0;
                const bool inScale = core::isPitchInScale(p, ctx.scale);
                if (isRoot) frame.set(x, y, PadRgb{40, 120, 255});
                else if (inScale) frame.set(x, y, PadRgb{36, 48, 64});
            }
        }
        return;
    }

    // ClipView: 16-step note sequencer grid with scale root tint & white playhead.
    const std::uint16_t mask = (ctx.selectedTrack < 8u) ? ctx.activeStepMask[ctx.selectedTrack] : 0u;
    for (std::size_t y = 0; y < PadGridRgbFrame::kRows; ++y) {
        const std::int32_t rowPitch = core::clipRowToMidiPitch(
            static_cast<std::int32_t>(y) + ctx.yScrollRows, 48, ctx.scale);
        const bool isRootRow = ((rowPitch - static_cast<std::int32_t>(ctx.scale.rootNote % 12u)) % 12 + 12) % 12 == 0;
        for (std::size_t x = 0; x < 16u; ++x) {
            if (ctx.playing && x == (ctx.playheadCol & 15u)) {
                frame.set(x, y, PadRgb{255, 255, 255});
            } else if (((static_cast<unsigned>(mask) >> x) & 1u) != 0u && y == 0u) {
                frame.set(x, y, PadRgb{30, 220, 160});
            } else if (isRootRow) {
                frame.set(x, y, PadRgb{16, 32, 72});
            }
        }
    }
}

} // namespace deluge::adapters::ui
