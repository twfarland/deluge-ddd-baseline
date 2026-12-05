// SPDX-License-Identifier: GPL-3.0-or-later
#include "semantic_ui.hpp"

#include <algorithm>
#include <cstdio>

namespace deluge::adapters::ui {

namespace {

const core::Note* findNoteAt(const core::Clip& clip, std::int32_t pitch, std::uint32_t tick, bool& isHead) noexcept {
    isHead = false;
    const std::uint64_t loopLen = clip.loopLength().value();
    const core::Note* tailMatch = nullptr;

    for (const auto& note : clip.notes()) {
        if (note.pitch().value() != pitch) {
            continue;
        }
        if (std::holds_alternative<core::SustainedLoop>(note.articulation())) {
            isHead = (tick == 0U);
            return &note;
        }
        const auto gate = std::get<core::FiniteGate>(note.articulation());
        const std::uint64_t start = note.onset().value();
        const std::uint64_t end = start + gate.duration.value();
        if (tick == start) {
            isHead = true;
            return &note;
        }
        if (tailMatch == nullptr) {
            if (tick > start && tick < end) {
                tailMatch = &note;
            } else if (end > loopLen && tick < (end - loopLen)) {
                // Wrapped finite tail crossing the loop boundary.
                tailMatch = &note;
            }
        }
    }
    return tailMatch;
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

    const std::uint64_t tickVal64 =
        static_cast<std::uint64_t>(view.scrollTicks) +
        static_cast<std::uint64_t>(pad.col) * static_cast<std::uint64_t>(view.ticksPerCol);
    const std::int32_t pitchVal = view.basePitch + static_cast<std::int32_t>(pad.row);
    auto pitch = core::Pitch::create(pitchVal);
    auto defaultVel = core::Velocity::create(100);
    if (!pitch || !defaultVel) {
        return actions;
    }

    if (!pressed) {
        if (view.heldHeadPad.has_value() && *view.heldHeadPad == pad) {
            view.heldHeadPad.reset();
            if (view.activeStepAudition.has_value()) {
                actions.push_back(AuditionPitchAction{*view.activeStepAudition, *defaultVel, false});
                view.activeStepAudition.reset();
            }
        }
        return actions;
    }

    if (tickVal64 >= static_cast<std::uint64_t>(clip.loopLength().value())) {
        return actions;
    }
    const auto tickVal = static_cast<std::uint32_t>(tickVal64);

    // CORE-003 / CORE-012: If holding a head pad on the same row and pressing a later column,
    // extend the held note into ONE head+tail note instead of creating a second onset.
    if (view.heldHeadPad.has_value() &&
        view.heldHeadPad->row == pad.row &&
        pad.col > view.heldHeadPad->col &&
        view.selectedNote.has_value()) {
        const std::uint64_t heldTick64 =
            static_cast<std::uint64_t>(view.scrollTicks) +
            static_cast<std::uint64_t>(view.heldHeadPad->col) * static_cast<std::uint64_t>(view.ticksPerCol);
        if (const core::Note* held = findNoteById(clip, *view.selectedNote)) {
            if (std::holds_alternative<core::FiniteGate>(held->articulation()) &&
                held->pitch().value() == pitchVal &&
                static_cast<std::uint64_t>(held->onset().value()) == heldTick64 &&
                held->onset().value() < tickVal) {
                const std::uint64_t newDur64 =
                    static_cast<std::uint64_t>(tickVal - held->onset().value()) +
                    static_cast<std::uint64_t>(view.ticksPerCol);
                if (newDur64 <= UINT32_MAX) {
                    if (auto dur = core::TickDuration::create(static_cast<std::uint32_t>(newDur64))) {
                        actions.push_back(ExtendHeldNoteAction{held->id(), *dur});
                    }
                }
                return actions;
            }
        }
    }

    bool isHead = false;
    const core::Note* hit = findNoteAt(clip, pitchVal, tickVal, isHead);

    if (hit != nullptr && !isHead) {
        // CORE-003 / CORE-012: Pressing an occupied tail shortens the existing note rather than adding a new onset.
        if (std::holds_alternative<core::FiniteGate>(hit->articulation())) {
            const std::uint32_t onsetVal = hit->onset().value();
            const std::uint32_t shortenDur = (tickVal > onsetVal)
                                                 ? (tickVal - onsetVal)
                                                 : ((clip.loopLength().value() - onsetVal) + tickVal);
            if (auto newDur = core::TickDuration::create(shortenDur)) {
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
        view.activeStepAudition = *pitch;
        actions.push_back(AuditionPitchAction{*pitch, *defaultVel, true});
    } else {
        view.activeStepAudition.reset();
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
            const std::uint64_t colTick64 =
                static_cast<std::uint64_t>(view.scrollTicks) +
                static_cast<std::uint64_t>(c) * static_cast<std::uint64_t>(view.ticksPerCol);
            if (colTick64 >= static_cast<std::uint64_t>(clip.loopLength().value())) {
                vm.cells[r][c] = PadVisualRole::Empty;
                continue;
            }
            bool isHead = false;
            const core::Note* n = findNoteAt(clip, rowPitch, static_cast<std::uint32_t>(colTick64), isHead);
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
