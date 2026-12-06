// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "arranger.hpp"
#include "project.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deluge::adapters::persistence {

enum class ImportError {
    MalformedXml,
    UnexpectedRootElement,
    InvalidAttributeValue,
    InvalidNoteHex,
    DomainValidationFailed,
    InputTooLarge
};

enum class DiagnosticSeverity { Info, Warning };

enum class DiagnosticCode {
    UnsupportedCommunityFirmware,
    UnsupportedCommunityTag,
    UnsupportedCommunityNoteFormat,
    UnsupportedConditionByte,
    IgnoredPresetNoteData,
    ClipPatchOverridePresent,
    UnsupportedArrangementOnlyTrack
};

struct ImportDiagnostic final {
    DiagnosticSeverity severity;
    DiagnosticCode code;
    std::string field;
    std::string message;
    bool operator==(const ImportDiagnostic&) const = default;
};

struct ImportedPatchSummary final {
    std::string name;
    std::string osc1Type;
    std::int32_t attack{0};
    std::int32_t decay{0};
    std::int32_t sustain{0};
    std::int32_t release{0};
    bool hasClipOverride{false};
    std::string mode;
    std::string osc2Type;
    std::string samplePath;
    std::int32_t lpfFrequency{0};
    std::int32_t lpfResonance{0};
    std::int32_t volume{0};
    std::int32_t pan{0};
    std::int32_t reverbAmount{0};
    std::int32_t delayFeedback{0};
    bool hasLpfFrequency{false};
    bool hasLpfResonance{false};
    bool hasVolume{false};
    bool hasPan{false};
    bool hasReverbAmount{false};
    bool hasDelayFeedback{false};
    std::vector<std::string> drumSamplePaths;
    bool operator==(const ImportedPatchSummary&) const = default;
};

struct ImportedSong final {
    std::string firmwareVersion;
    core::Project project;
    std::vector<ImportedPatchSummary> trackPatches;
    std::vector<ImportDiagnostic> diagnostics;
    std::optional<core::Arrangement> arrangement{};
    std::uint16_t bpm{120};
};

// CORE-002: Synth and Kit presets intentionally exclude note patterns.
struct ImportedSynthPreset final {
    std::string firmwareVersion;
    ImportedPatchSummary patch;
    std::vector<ImportDiagnostic> diagnostics;
};

struct ImportedKitPreset final {
    std::string firmwareVersion;
    std::vector<ImportedPatchSummary> drumPatches;
    std::vector<ImportDiagnostic> diagnostics;
};

// Pure byte-span anti-corruption boundary: no filesystem discovery or globals.
std::expected<ImportedSong, ImportError> importOfficialSongXml(std::string_view xmlBytes);
std::expected<ImportedSynthPreset, ImportError> importOfficialSynthPresetXml(std::string_view xmlBytes);
std::expected<ImportedKitPreset, ImportError> importOfficialKitPresetXml(std::string_view xmlBytes);

} // namespace deluge::adapters::persistence
