// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sd_safety.hpp"
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace deluge::adapters::platform {

class PlatformStorageBackend;

// Official 4.1.4 Global Settings persisted safely inside /DELUGE_DDD/SETTINGS.XML.
struct GlobalSettings final {
    std::uint16_t defaultBpm{120};
    std::int8_t defaultSwing{0};
    std::uint8_t defaultRootNote{0};
    std::uint8_t defaultScalePreset{0};
    bool metronomeEnabled{false};
    float inputMonitorGain{0.0f};      // [0.0, 1.0] SSI0 RX monitoring level
    std::int16_t cv1TransposeCents{0}; // [-1200, +1200] calibration offset
    std::int16_t cv2TransposeCents{0}; // [-1200, +1200] calibration offset
    std::uint8_t gateSTrigMask{0};     // bit i = 1 -> Gate i uses S-Trig instead of V-Trig
    bool midiClockOutEnabled{true};
    bool midiClockInEnabled{false};
    bool midiThruEnabled{false};
    std::uint8_t triggerClockPpqn{24}; // 1, 2, 4, 8, 12, 24, 48
    bool operator==(const GlobalSettings&) const = default;
};

enum class SettingsError { MalformedXml, SdPolicyViolation, StorageFailure };

std::string exportGlobalSettingsXml(const GlobalSettings& s);
std::expected<GlobalSettings, SettingsError> importGlobalSettingsXml(std::string_view xml);

std::expected<std::string, SettingsError> saveGlobalSettingsSandboxed(
    const GlobalSettings& settings, const SdPathPolicy& policy, PlatformStorageBackend& storage);
std::expected<GlobalSettings, SettingsError> loadGlobalSettingsSandboxed(
    const SdPathPolicy& policy, const PlatformStorageBackend& storage);

} // namespace deluge::adapters::platform
