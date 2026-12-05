// SPDX-License-Identifier: GPL-3.0-or-later
#include "semantic_ui.hpp"

#include <algorithm>
#include <cstdio>

namespace deluge::adapters::ui {

namespace {

const core::Note* findNoteAt(const core::Clip& clip, std::int32_t pitch, std::uint32_t tick, bool& isHead) noexcept {
    isHead = false;
    for (const auto& note : clip.notes()) {
        if (note.pitch().value() != pitch) {
            continue;
        }
        if (std::holds_alternative<core::SustainedLoop>(note.articulation())) {
            isHead = (tick == 0U);
            return &note;
        }
        const auto gate = std::get<core::FiniteGate>(note.articulation());
        const std::uint32_t start = note.onset().value();
        const std::uint64_t end = static_cast<std::uint64_t>(start) + gate.duration.value();
        if (tick == start) {
            isHead = true;
            return &note;
        }
        if (tick > start && tick < end) {
            isHead = false;
            return &note;
        }
    }
    return nullptr;
}

const core::Note* findNoteById(const core::Clip& clip, core::NoteId id) noexcept {
    for (const auto& note : clip.notes()) {
        if (note.id() == id) {
            return &note;
        }
    }
    return nullptr;
}

} // namespace

std::vector<UiAction> SemanticGestureInterpreter::handleGridPad(
    const core::Clip& clip,
    ClipGridViewState& view,
    PadCoord pad,
    bool pressed) {
    std::vector<UiAction> actions;
    if (pad.col >= kGridCols || pad.row >= kGridRows || view.ticksPerCol == 0U) {
        return actions;
    }

    const std::uint32_t tickVal = view.scrollTicks + static_cast<std::uint32_t>(pad.col) * view.ticksPerCol;
    const std::int32_t pitchVal = view.basePitch + static_cast<std::int32_t>(pad.row);
    auto pitch = core::Pitch::create(pitchVal);
    auto defaultVel = core::Velocity::create(100);
    if (!pitch || !defaultVel) {
        return actions;
    }

    if (!pressed) {
        if (view.heldHeadPad.has_value() && *view.heldHeadPad == pad) {
            view.heldHeadPad.reset();
            if (!view.transportRunning) {
                actions.push_back(AuditionPitchAction{*pitch, *defaultVel, false});
            }
        }
        return actions;
    }

    if (tickVal >= clip.loopLength().value()) {
        return actions;
    }

    // CORE-003 / CORE-012: If holding a head pad on the same row and pressing a later column,
    // extend the held note into ONE head+tail note instead of creating a second onset.
    if (view.heldHeadPad.has_value() &&
        view.heldHeadPad->row == pad.row &&
        pad.col > view.heldHeadPad->col &&
        view.selectedNote.has_value()) {
        if (const core::Note* held = findNoteById(clip, *view.selectedNote)) {
            const std::uint32_t newDurVal = (tickVal - held->onset().value()) + view.ticksPerCol;
            if (auto dur = core::TickDuration::create(newDurVal)) {
                actions.push_back(ExtendHeldNoteAction{held->id(), *dur});
            }
            return actions;
        }
    }

    bool isHead = false;
    const core::Note* hit = findNoteAt(clip, pitchVal, tickVal, isHead);

    if (hit != nullptr && !isHead) {
        // CORE-003 / CORE-012: Pressing an occupied tail shortens the existing note rather than adding a new onset.
        if (std::holds_alternative<core::FiniteGate>(hit->articulation()) && tickVal > hit->onset().value()) {
            if (auto newDur = core::TickDuration::create(tickVal - hit->onset().value())) {
                actions.push_back(ShortenNoteTailAction{hit->id(), *newDur});
            }
        }
        view.selectedNote = hit->id();
        return actions;
    }

    // Either empty cell (enter new head) or existing head (toggle off).
    auto onset = core::TickPosition::create(tickVal);
    auto defaultDur = core::TickDuration::create(view.ticksPerCol);
    if (onset && defaultDur) {
        actions.push_back(ToggleStepHeadAction{*onset, *pitch, *defaultDur});
    }

    if (hit != nullptr && isHead) {
        view.selectedNote = hit->id();
        view.heldHeadPad = pad;
    } else {
        view.heldHeadPad = pad;
    }

    // CORE-012: Step grid selection/entry auditions ONLY while transport is stopped.
    if (!view.transportRunning) {
        actions.push_back(AuditionPitchAction{*pitch, *defaultVel, true});
    }
    return actions;
}

std::vector<UiAction> SemanticGestureInterpreter::handleAuditionPad(
    const ClipGridViewState& view,
    std::uint8_t row,
    bool pressed) {
    std::vector<UiAction> actions;
    if (row >= kGridRows) {
        return actions;
    }
    auto pitch = core::Pitch::create(view.basePitch + static_cast<std::int32_t>(row));
    auto vel = core::Velocity::create(100);
    if (pitch && vel) {
        // CORE-012: Dedicated audition pad works whether transport is stopped OR running.
        actions.push_back(AuditionPitchAction{*pitch, *vel, pressed});
    }
    return actions;
}

PadGridViewModel renderClipGridView(
    const core::Clip& clip,
    const ClipGridViewState& view,
    std::optional<core::TickPosition> playhead) {
    PadGridViewModel vm{};
    if (view.ticksPerCol == 0U) {
        return vm;
    }

    for (std::uint8_t r = 0; r < kGridRows; ++r) {
        const std::int32_t rowPitch = view.basePitch + static_cast<std::int32_t>(r);
        for (std::uint8_t c = 0; c < kGridCols; ++c) {
            const std::uint32_t colTick = view.scrollTicks + static_cast<std::uint32_t>(c) * view.ticksPerCol;
            if (colTick >= clip.loopLength().value()) {
                vm.cells[r][c] = PadVisualRole::Empty;
                continue;
            }
            bool isHead = false;
            const core::Note* n = findNoteAt(clip, rowPitch, colTick, isHead);
            if (n == nullptr) {
                vm.cells[r][c] = PadVisualRole::Empty;
            } else if (std::holds_alternative<core::SustainedLoop>(n->articulation())) {
                vm.cells[r][c] = PadVisualRole::SustainedDrone;
            } else {
                vm.cells[r][c] = isHead ? PadVisualRole::NoteHead : PadVisualRole::NoteTail;
            }
        }
    }

    if (playhead.has_value() && playhead->value() >= view.scrollTicks) {
        const std::uint32_t col = (playhead->value() - view.scrollTicks) / view.ticksPerCol;
        if (col < kGridCols) {
            vm.playheadCol = static_cast<std::uint8_t>(col);
        }
    }
    return vm;
}

OledDisplayModel renderOledDisplay(const core::Clip& clip, const ClipGridViewState& view) {
    OledDisplayModel out{};
    out.title = "CLIP " + std::to_string(clip.id().value());
    out.statusTag = view.transportRunning ? "PLAY" : "STOP";
    if (view.crossScreenEnabled) {
        out.statusTag += " XSCR";
    }
    if (view.selectedNote.has_value()) {
        if (const core::Note* n = findNoteById(clip, *view.selectedNote)) {
            const auto cond = n->condition();
            if (const auto* lp = std::get_if<core::LatchedPercent>(&cond)) {
                out.detail = "PROB " + std::to_string(lp->percent.value()) + "% LATCHING";
            } else if (const auto* fp = std::get_if<core::FreshPercent>(&cond)) {
                out.detail = "PROB " + std::to_string(fp->percent.value()) + "%";
            } else if (const auto* it = std::get_if<core::Iteration>(&cond)) {
                out.detail = "ITER " + std::to_string(it->numerator()) + " OF " + std::to_string(it->denominator());
            } else {
                out.detail = "NOTE P" + std::to_string(n->pitch().value()) + " V" + std::to_string(n->velocity().value());
            }
            return out;
        }
    }
    out.detail = "LEN " + std::to_string(clip.loopLength().value()) + " ZOOM " + std::to_string(view.ticksPerCol);
    return out;
}

NumericDisplayModel renderNumericDisplay(const core::Clip& clip, const ClipGridViewState& view) {
    NumericDisplayModel out{};
    char buf[16]{};
    if (view.selectedNote.has_value()) {
        if (const core::Note* n = findNoteById(clip, *view.selectedNote)) {
            const auto cond = n->condition();
            if (const auto* lp = std::get_if<core::LatchedPercent>(&cond)) {
                std::snprintf(buf, sizeof(buf), "%2u  ", static_cast<unsigned>(lp->percent.value()));
                for (std::size_t i = 0; i < 4; ++i) out.chars[i] = buf[i];
                // Official 4.0 numeric convention: decimal dot indicates latched probability.
                out.dots[1] = true;
                return out;
            }
            if (const auto* fp = std::get_if<core::FreshPercent>(&cond)) {
                std::snprintf(buf, sizeof(buf), "%2u  ", static_cast<unsigned>(fp->percent.value()));
                for (std::size_t i = 0; i < 4; ++i) out.chars[i] = buf[i];
                return out;
            }
            if (const auto* it = std::get_if<core::Iteration>(&cond)) {
                std::snprintf(buf, sizeof(buf), "%uOF%u", static_cast<unsigned>(it->numerator()),
                              static_cast<unsigned>(it->denominator()));
                for (std::size_t i = 0; i < 4; ++i) out.chars[i] = buf[i];
                return out;
            }
        }
    }
    std::snprintf(buf, sizeof(buf), "C%03u", static_cast<unsigned>(clip.id().value() % 1000U));
    for (std::size_t i = 0; i < 4; ++i) out.chars[i] = buf[i];
    out.dots[3] = view.transportRunning;
    return out;
}

} // namespace deluge::adapters::ui
