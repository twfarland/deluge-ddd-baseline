// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "musical_feel.hpp"
#include "oled_menu_tree.hpp"
#include "pad_grid_renderer.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace deluge::adapters::ui {

// Official Deluge 4.1.4 primary performance/editing views (Guidebook Ch. 2, 3, 7, 8).
enum class OfficialViewMode : std::uint8_t {
    SongView = 0,
    ClipView,
    KeyboardView,
    ArrangerView
};

// Official 4.1.4 Gold-Knob parameter banks (upper/lower mod encoders).
enum class GoldKnobBank : std::uint8_t {
    Lpf = 0,
    Hpf,
    FxSends,
    SidechainDelay,
    ArpRateGate,
    Count
};

struct UiNoOp final {};
struct UiToggleStep final { std::uint8_t trackIndex{0}; std::uint8_t stepCol{0}; std::int32_t pitch{60}; };
struct UiAuditionPad final { std::uint8_t trackIndex{0}; std::int32_t pitch{60}; bool pressed{false}; };
struct UiToggleTrackMute final { std::uint8_t trackIndex{0}; };
struct UiLaunchSection final { std::uint8_t sectionId{0}; };
struct UiToggleTransport final {};
struct UiUndoEdit final {};
struct UiRedoEdit final {};
struct UiMultiplyClip final { std::uint8_t trackIndex{0}; };
struct UiToggleStutter final {};
struct UiSaveSandbox final {};

using HardwareUiAction = std::variant<
    UiNoOp,
    UiToggleStep,
    UiAuditionPad,
    UiToggleTrackMute,
    UiLaunchSection,
    UiToggleTransport,
    UiUndoEdit,
    UiRedoEdit,
    UiMultiplyClip,
    UiToggleStutter,
    UiSaveSandbox>;

struct MultiViewGridContext final {
    OfficialViewMode view{OfficialViewMode::SongView};
    std::uint8_t trackCount{1};
    std::uint8_t selectedTrack{0};
    std::uint8_t activeSection{0};
    std::uint8_t playheadCol{0};
    bool playing{false};
    bool browserOpen{false};
    std::int32_t yScrollRows{0};
    std::int32_t baseKeyboardNote{48};
    core::ScaleConfig scale{};
    std::array<bool, 8> trackMuted{};
    std::array<bool, 8> trackIsKit{};
    std::array<std::uint16_t, 8> activeStepMask{};
};

// Pure, host-testable Official 4.1.4 multi-view UI state machine (0 globals, 0 heap allocs).
class DelugeUiController final {
public:
    [[nodiscard]] OfficialViewMode viewMode() const noexcept { return viewMode_; }
    [[nodiscard]] GoldKnobBank goldBank() const noexcept { return goldBank_; }
    [[nodiscard]] std::uint8_t selectedTrack() const noexcept { return selectedTrack_; }
    [[nodiscard]] std::int32_t yScrollRows() const noexcept { return yScrollRows_; }
    [[nodiscard]] const core::ScaleConfig& scale() const noexcept { return scale_; }
    [[nodiscard]] OledMenuController& menu() noexcept { return menu_; }
    [[nodiscard]] const OledMenuController& menu() const noexcept { return menu_; }

    void setViewMode(OfficialViewMode m) noexcept { viewMode_ = m; }
    void cycleViewMode() noexcept;
    void cycleGoldBank() noexcept;
    void setSelectedTrack(std::uint8_t idx, std::uint8_t trackCount) noexcept;
    void scrollY(int delta) noexcept;
    void setScale(core::ScaleConfig cfg) noexcept { scale_ = cfg; }

    [[nodiscard]] HardwareUiAction handlePad(
        PicPadCoord pad, bool isPress, std::uint8_t trackCount, bool selectedTrackIsKit) noexcept;

    static void renderPadGridForView(PadGridRgbFrame& frame, const MultiViewGridContext& ctx) noexcept;

private:
    OfficialViewMode viewMode_{OfficialViewMode::SongView};
    GoldKnobBank goldBank_{GoldKnobBank::Lpf};
    std::uint8_t selectedTrack_{0};
    std::int32_t yScrollRows_{0};
    core::ScaleConfig scale_{};
    OledMenuController menu_{};
};

} // namespace deluge::adapters::ui
