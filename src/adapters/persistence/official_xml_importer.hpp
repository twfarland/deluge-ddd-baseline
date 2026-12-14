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

struct ImportedSampleZone final {
    std::string fileName;
    std::int32_t rangeTopNote{127};
    std::uint64_t startSamplePos{0};
    std::uint64_t endSamplePos{0};
    bool reversed{false};
    std::int8_t transpose{0};
    bool operator==(const ImportedSampleZone&) const = default;
};

struct ImportedPatchCable final {
    std::string source;
    std::string destination;
    std::int32_t amount{0};
    bool operator==(const ImportedPatchCable&) const = default;
};

struct ImportedUnisonSummary final {
    std::uint8_t num{1};
    std::int8_t detune{8};
    std::uint8_t stereoSpread{0};
    bool operator==(const ImportedUnisonSummary&) const = default;
};

struct ImportedArpSummary final {
    std::string mode{"off"};
    std::uint8_t numOctaves{1};
    std::optional<std::int32_t> gate;
    std::optional<std::int32_t> rate;
    bool operator==(const ImportedArpSummary&) const = default;
};

struct ImportedModKnob final {
    std::string controlsParam;
    std::string patchAmountFromSource;
    bool operator==(const ImportedModKnob&) const = default;
};

struct ImportedParamOverride final {
    std::string name;
    std::int32_t value{0};
    bool hasAutomation{false};
    bool operator==(const ImportedParamOverride&) const = default;
};

struct ImportedAutomationNode final {
    std::uint32_t tick{0};
    std::int32_t value{0};
    bool interpolated{false};
    bool operator==(const ImportedAutomationNode&) const = default;
};

struct ImportedAutomationLane final {
    std::string paramName;
    std::vector<ImportedAutomationNode> nodes;
    bool operator==(const ImportedAutomationLane&) const = default;
};

struct ImportedSongMeta final {
    std::int8_t swingAmount{0};
    std::uint32_t swingInterval{6};
    std::uint8_t rootNote{0};
    bool inKeyMode{true};
    std::uint16_t scaleMask{0x0AB5u};
    std::string scaleName;
    std::int32_t xScroll{0};
    std::uint32_t xZoom{1};
    std::uint16_t ticksPerQuarter{24u};
    // Song-level Official 4.x FX & master <songParams>
    std::string modFxType;
    bool delayPingPong{true};
    bool delayAnalog{false};
    std::uint8_t delaySyncLevel{7};
    std::optional<std::int32_t> reverbRoomSize;
    std::optional<std::int32_t> reverbDampening;
    std::optional<std::int32_t> reverbWidth;
    std::optional<std::int32_t> reverbPan;
    std::optional<std::int32_t> masterVolume;
    std::optional<std::int32_t> masterPan;
    std::optional<std::int32_t> masterReverbAmount;
    std::optional<std::int32_t> masterDelayRate;
    std::optional<std::int32_t> masterDelayFeedback;
    std::optional<std::int32_t> masterLpfFrequency;
    std::optional<std::int32_t> masterLpfResonance;
    std::optional<std::int32_t> masterHpfFrequency;
    std::optional<std::int32_t> masterHpfResonance;
    std::optional<std::int32_t> masterBass;
    std::optional<std::int32_t> masterTreble;
    std::optional<std::int32_t> masterModFxRate;
    std::optional<std::int32_t> masterModFxDepth;
    std::optional<std::int32_t> masterBitcrushAmount;
    std::optional<std::int32_t> masterSampleRateReduction;
    bool operator==(const ImportedSongMeta&) const = default;
};

struct ImportedDrumPatch final {
    std::string name;
    std::string samplePath;
    std::uint64_t sampleStart{0};
    std::uint64_t sampleEnd{0};
    bool reversed{false};
    std::string loopMode;
    std::int8_t transpose{0};
    std::int8_t cents{0};
    std::uint8_t chokeGroup{0};
    std::optional<std::int32_t> sidechainSend;
    std::optional<std::int32_t> volume;
    std::optional<std::int32_t> pan;
    std::optional<std::int32_t> lpfFrequency;
    std::optional<std::int32_t> lpfResonance;
    std::optional<std::int32_t> hpfFrequency;
    std::optional<std::int32_t> reverbAmount;
    std::optional<std::int32_t> delayFeedback;
    std::optional<std::int32_t> delayRate;
    std::int32_t attack{0};
    std::int32_t decay{0};
    std::int32_t sustain{0};
    std::int32_t release{0};
    bool operator==(const ImportedDrumPatch&) const = default;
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
    std::optional<std::int32_t> lpfFrequency;
    std::optional<std::int32_t> lpfResonance;
    std::optional<std::int32_t> volume;
    std::optional<std::int32_t> pan;
    std::optional<std::int32_t> reverbAmount;
    std::optional<std::int32_t> delayFeedback;
    std::vector<std::string> drumSamplePaths;

    // Official 4.1.4 complete sound/kit/midi/cv/audio patch metadata
    std::string polyphonic;
    std::string lpfMode;
    std::string hpfMode;
    std::string modFxType;
    std::uint8_t voicePriority{1};
    std::uint8_t clippingAmount{0};
    std::int8_t timeStretchAmount{0};
    std::string lfo1Type;
    std::uint8_t lfo1SyncLevel{0};
    std::string lfo2Type;
    std::uint8_t lfo2SyncLevel{0};
    bool delayPingPong{true};
    bool delayAnalog{false};
    std::uint8_t delaySyncLevel{0};
    std::optional<std::int32_t> reverbRoomSize;
    std::optional<std::int32_t> reverbDamping;
    std::optional<std::int32_t> reverbWidth;
    std::uint8_t sidechainSyncLevel{0};
    std::optional<std::int32_t> modulator1Amount;
    std::optional<std::int32_t> modulator2Amount;
    std::optional<std::int32_t> modulator1Feedback;
    std::optional<std::int32_t> modulator2Feedback;
    std::optional<std::int32_t> carrier1Feedback;
    std::optional<std::int32_t> carrier2Feedback;
    std::int8_t soundTranspose{0};
    std::int8_t mod1Transpose{0};
    std::int8_t mod1Cents{0};
    std::int8_t mod2Transpose{0};
    std::int8_t mod2Cents{0};
    bool mod2ToMod1{false};
    std::uint64_t sampleStart{0};
    std::uint64_t sampleEnd{0};
    std::optional<std::int32_t> oscAPulseWidth;
    std::optional<std::int32_t> oscBPulseWidth;
    std::optional<std::int32_t> modFxOffset;
    std::optional<std::int32_t> modFxFeedback;
    std::vector<ImportedDrumPatch> drumPatches;
    std::uint8_t chokeGroup{0};
    std::vector<std::uint8_t> drumChokeGroups;
    std::int8_t osc1Transpose{0};
    std::int8_t osc1Cents{0};
    std::int8_t osc2Transpose{0};
    std::int8_t osc2Cents{0};
    bool osc2Sync{false};
    bool sampleReversed{false};
    bool timeStretchEnable{false};
    std::string sampleLoopMode;
    std::optional<std::int32_t> hpfFrequency;
    std::optional<std::int32_t> hpfResonance;
    std::optional<std::int32_t> env2Attack;
    std::optional<std::int32_t> env2Decay;
    std::optional<std::int32_t> env2Sustain;
    std::optional<std::int32_t> env2Release;
    std::optional<std::int32_t> lfo1Rate;
    std::optional<std::int32_t> lfo2Rate;
    std::optional<std::int32_t> oscAVolume;
    std::optional<std::int32_t> oscBVolume;
    std::optional<std::int32_t> noiseVolume;
    std::optional<std::int32_t> portamento;
    std::optional<std::int32_t> delayRate;
    std::optional<std::int32_t> modFxRate;
    std::optional<std::int32_t> modFxDepth;
    std::optional<std::int32_t> bitcrushAmount;
    std::optional<std::int32_t> sampleRateReduction;
    std::optional<std::int32_t> bass;
    std::optional<std::int32_t> treble;
    std::optional<std::int32_t> compressorShape;
    std::optional<std::int32_t> sidechainSend;
    std::vector<ImportedSampleZone> sampleZones;
    std::vector<ImportedPatchCable> patchCables;
    ImportedUnisonSummary unison{};
    ImportedArpSummary arpeggiator{};
    std::optional<std::uint8_t> midiChannel;
    std::optional<std::uint8_t> cvChannel;
    std::vector<ImportedModKnob> modKnobs;
    std::vector<ImportedParamOverride> clipParamOverrides;
    std::vector<ImportedAutomationLane> automationLanes;
    bool hasAutomation{false};
    bool clipInKeyMode{true};
    std::int32_t clipYScroll{0};
    bool clipIsPlaying{true};
    bool clipIsSoloing{false};
    std::int8_t clipColourOffset{0};
    bool clipAffectEntire{false};
    std::uint16_t selectedDrumIndex{0};
    std::vector<std::uint8_t> drumMidiChannels;
    std::vector<std::uint8_t> drumGateChannels;
    std::vector<bool> noteRowMuted;
    std::vector<std::int8_t> noteRowColourOffsets;
    bool operator==(const ImportedPatchSummary&) const = default;
};

struct ImportedSong final {
    std::string firmwareVersion;
    core::Project project;
    std::vector<ImportedPatchSummary> trackPatches;
    std::vector<ImportDiagnostic> diagnostics;
    std::optional<core::Arrangement> arrangement{};
    std::uint16_t bpm{120};
    ImportedSongMeta meta{};
    std::vector<core::ClipId> initialPlayingClips{};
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
