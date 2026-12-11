// SPDX-License-Identifier: GPL-3.0-or-later
#include "global_settings.hpp"
#include "mini_xml_parser.hpp"
#include "platform_shell.hpp"
#include <algorithm>
#include <charconv>
#include <optional>

namespace deluge::adapters::platform {
namespace {

template <typename Int>
std::optional<Int> parseIntAttr(const persistence::detail::XmlNode& n, std::string_view key) noexcept {
    auto sv = n.attr(key);
    if (!sv || sv->empty()) return std::nullopt;
    Int v{};
    const auto [ptr, ec] = std::from_chars(sv->data(), sv->data() + sv->size(), v, 10);
    if (ec != std::errc{} || ptr != sv->data() + sv->size()) return std::nullopt;
    return v;
}

bool parseBoolAttr(const persistence::detail::XmlNode& n, std::string_view key, bool fallback) noexcept {
    auto sv = n.attr(key);
    if (!sv) return fallback;
    return (*sv == "1" || *sv == "true");
}

} // namespace

std::string exportGlobalSettingsXml(const GlobalSettings& s) {
    const int monPct = std::clamp(static_cast<int>(s.inputMonitorGain * 100.0f + 0.5f), 0, 100);
    std::string out;
    out.reserve(512u);
    out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<settings firmwareVersion=\"4.1.4\"";
    out += " defaultBpm=\"" + std::to_string(std::clamp<std::uint16_t>(s.defaultBpm, 20u, 300u)) + "\"";
    out += " defaultSwing=\"" + std::to_string(std::clamp<int>(s.defaultSwing, -49, 49)) + "\"";
    out += " defaultRootNote=\"" + std::to_string(s.defaultRootNote % 12u) + "\"";
    out += " defaultScalePreset=\"" + std::to_string(std::min<std::uint8_t>(s.defaultScalePreset, 13u)) + "\"";
    out += " metronomeEnabled=\"" + std::string(s.metronomeEnabled ? "1" : "0") + "\"";
    out += " inputMonitorPct=\"" + std::to_string(monPct) + "\"";
    out += " cv1TransposeCents=\"" + std::to_string(std::clamp<int>(s.cv1TransposeCents, -1200, 1200)) + "\"";
    out += " cv2TransposeCents=\"" + std::to_string(std::clamp<int>(s.cv2TransposeCents, -1200, 1200)) + "\"";
    out += " gateSTrigMask=\"" + std::to_string(s.gateSTrigMask & 0x0Fu) + "\"";
    out += " midiClockOut=\"" + std::string(s.midiClockOutEnabled ? "1" : "0") + "\"";
    out += " midiClockIn=\"" + std::string(s.midiClockInEnabled ? "1" : "0") + "\"";
    out += " midiThru=\"" + std::string(s.midiThruEnabled ? "1" : "0") + "\"";
    out += " triggerClockPpqn=\"" + std::to_string(std::clamp<std::uint8_t>(s.triggerClockPpqn, 1u, 48u)) + "\" />\n";
    return out;
}

std::expected<GlobalSettings, SettingsError> importGlobalSettingsXml(std::string_view xml) {
    auto root = persistence::detail::parseXmlDocument(xml);
    if (!root || root->name != "settings") return std::unexpected(SettingsError::MalformedXml);
    GlobalSettings s{};
    if (auto v = parseIntAttr<int>(*root, "defaultBpm")) s.defaultBpm = static_cast<std::uint16_t>(std::clamp(*v, 20, 300));
    if (auto v = parseIntAttr<int>(*root, "defaultSwing")) s.defaultSwing = static_cast<std::int8_t>(std::clamp(*v, -49, 49));
    if (auto v = parseIntAttr<int>(*root, "defaultRootNote")) s.defaultRootNote = static_cast<std::uint8_t>(std::clamp(*v, 0, 11));
    if (auto v = parseIntAttr<int>(*root, "defaultScalePreset")) s.defaultScalePreset = static_cast<std::uint8_t>(std::clamp(*v, 0, 13));
    s.metronomeEnabled = parseBoolAttr(*root, "metronomeEnabled", false);
    if (auto v = parseIntAttr<int>(*root, "inputMonitorPct")) s.inputMonitorGain = static_cast<float>(std::clamp(*v, 0, 100)) / 100.0f;
    if (auto v = parseIntAttr<int>(*root, "cv1TransposeCents")) s.cv1TransposeCents = static_cast<std::int16_t>(std::clamp(*v, -1200, 1200));
    if (auto v = parseIntAttr<int>(*root, "cv2TransposeCents")) s.cv2TransposeCents = static_cast<std::int16_t>(std::clamp(*v, -1200, 1200));
    if (auto v = parseIntAttr<int>(*root, "gateSTrigMask")) s.gateSTrigMask = static_cast<std::uint8_t>(*v & 0x0F);
    s.midiClockOutEnabled = parseBoolAttr(*root, "midiClockOut", true);
    s.midiClockInEnabled = parseBoolAttr(*root, "midiClockIn", false);
    s.midiThruEnabled = parseBoolAttr(*root, "midiThru", false);
    if (auto v = parseIntAttr<int>(*root, "triggerClockPpqn")) s.triggerClockPpqn = static_cast<std::uint8_t>(std::clamp(*v, 1, 48));
    return s;
}

std::expected<std::string, SettingsError> saveGlobalSettingsSandboxed(
    const GlobalSettings& settings, const SdPathPolicy& policy, PlatformStorageBackend& storage) {
    auto safe = policy.redirectSavePath("/SETTINGS.XML");
    if (!safe) return std::unexpected(SettingsError::SdPolicyViolation);
    auto verified = policy.validateWrite(*safe);
    if (!verified) return std::unexpected(SettingsError::SdPolicyViolation);
    if (!storage.writeTextFile(*verified, exportGlobalSettingsXml(settings))) {
        return std::unexpected(SettingsError::StorageFailure);
    }
    return *verified;
}

std::expected<GlobalSettings, SettingsError> loadGlobalSettingsSandboxed(
    const SdPathPolicy& policy, const PlatformStorageBackend& storage) {
    auto safe = policy.redirectSavePath("/SETTINGS.XML");
    if (!safe) return std::unexpected(SettingsError::SdPolicyViolation);
    auto verified = policy.validateRead(*safe);
    if (!verified) return std::unexpected(SettingsError::SdPolicyViolation);
    auto text = storage.readTextFile(*verified);
    if (!text) return std::unexpected(SettingsError::StorageFailure);
    return importGlobalSettingsXml(*text);
}

} // namespace deluge::adapters::platform
