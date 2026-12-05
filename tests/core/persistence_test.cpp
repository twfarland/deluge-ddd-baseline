// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include "CppUTest/TestHarness.h"
#include <fstream>
#include <sstream>
#include <string>

using namespace deluge::core;
using namespace deluge::adapters::persistence;

namespace {
std::string readFixture(const char* filename) {
    const std::string path = std::string(DELUGE_FIXTURES_DIR) + "/" + filename;
    std::ifstream in(path, std::ios::binary);
    CHECK_TRUE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool hasDiag(const std::vector<ImportDiagnostic>& diags, DiagnosticCode code) {
    for (const auto& d : diags) {
        if (d.code == code) return true;
    }
    return false;
}
} // namespace

TEST_GROUP(CorePersistenceOfficialXml) {};

TEST(CorePersistenceOfficialXml, ImportsOfficial414SongIntoValidatedProject) {
    const auto xml = readFixture("song_official_414.xml");
    auto imported = importOfficialSongXml(xml);
    CHECK_TRUE(imported.has_value());
    CHECK_EQUAL(std::string("4.1.4"), imported->firmwareVersion);

    // 2 tracks (Synth "Lead1", Kit "Kit1") and 2 sections (0, 1)
    CHECK_EQUAL(2u, imported->project.tracks().size());
    CHECK_EQUAL(2u, imported->project.sections().size());
    CHECK_TRUE(imported->project.tracks()[0].kind() == TrackKind::Synth);
    CHECK_TRUE(imported->project.tracks()[1].kind() == TrackKind::Kit);
    CHECK_EQUAL(2u, imported->project.tracks()[0].clips().size());
    CHECK_EQUAL(1u, imported->project.tracks()[1].clips().size());

    // Verify Synth Clip 0 notes: Always finite, Always SustainedLoop, FreshPercent 50%, LatchedPercent 50%
    const auto& synthClip0 = std::get<SynthClip>(imported->project.tracks()[0].clips()[0]).clip;
    CHECK_EQUAL(24u, synthClip0.loopLength().value());
    CHECK_EQUAL(4u, synthClip0.notes().size());
    CHECK_TRUE(std::holds_alternative<FiniteGate>(synthClip0.notes()[0].articulation()));
    CHECK_TRUE(std::holds_alternative<Always>(synthClip0.notes()[0].condition()));
    CHECK_TRUE(std::holds_alternative<SustainedLoop>(synthClip0.notes()[1].articulation()));
    CHECK_TRUE(std::holds_alternative<FreshPercent>(synthClip0.notes()[2].condition()));
    CHECK_EQUAL(50u, std::get<FreshPercent>(synthClip0.notes()[2].condition()).percent.value());
    CHECK_TRUE(std::holds_alternative<LatchedPercent>(synthClip0.notes()[3].condition()));
    CHECK_EQUAL(50u, std::get<LatchedPercent>(synthClip0.notes()[3].condition()).percent.value());

    // Verify Kit Clip rows: Row 0 length 24 (Always), Row 1 independent length 18 (Iteration 2-of-2)
    const auto& kitClip = std::get<KitClip>(imported->project.tracks()[1].clips()[0]);
    CHECK_EQUAL(2u, kitClip.rows().size());
    CHECK_EQUAL(24u, kitClip.rows()[0].loopLength().value());
    CHECK_EQUAL(18u, kitClip.rows()[1].loopLength().value());
    CHECK_EQUAL(1u, kitClip.rows()[1].notes().size());
    CHECK_TRUE(std::holds_alternative<Iteration>(kitClip.rows()[1].notes()[0].condition()));
    const auto iter = std::get<Iteration>(kitClip.rows()[1].notes()[0].condition());
    CHECK_EQUAL(2u, iter.numerator());
    CHECK_EQUAL(2u, iter.denominator());

    // Clip-level patch override flagged explicitly (ADR A023) without mutating Track base patch
    CHECK_TRUE(imported->trackPatches[0].hasClipOverride);
    CHECK_EQUAL(24, imported->trackPatches[0].release); // base track patch untouched
    CHECK_TRUE(hasDiag(imported->diagnostics, DiagnosticCode::ClipPatchOverridePresent));
    CHECK_FALSE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedCommunityTag));
}

TEST(CorePersistenceOfficialXml, PresetsExcludeNotePatternsCore002) {
    const auto synthXml = readFixture("synth_preset_414.xml");
    auto synth = importOfficialSynthPresetXml(synthXml);
    CHECK_TRUE(synth.has_value());
    CHECK_EQUAL(std::string("4.1.4"), synth->firmwareVersion);
    CHECK_EQUAL(std::string("WarmSaw"), synth->patch.name);
    CHECK_EQUAL(std::string("saw"), synth->patch.osc1Type);
    CHECK_EQUAL(10, synth->patch.attack);
    CHECK_EQUAL(800, synth->patch.sustain);
    CHECK_EQUAL(0u, synth->diagnostics.size());

    const auto kitXml = readFixture("kit_preset_414.xml");
    auto kit = importOfficialKitPresetXml(kitXml);
    CHECK_TRUE(kit.has_value());
    CHECK_EQUAL(2u, kit->drumPatches.size());
    CHECK_EQUAL(std::string("Kick"), kit->drumPatches[0].name);
    CHECK_EQUAL(std::string("Hat"), kit->drumPatches[1].name);
    CHECK_EQUAL(0u, kit->diagnostics.size());

    // If a preset unexpectedly embeds noteRows, it emits an explicit diagnostic and excludes notes.
    const std::string dirtyPreset =
        "<sound firmwareVersion=\"4.1.4\" name=\"Dirty\"><noteRows><noteRow y=\"60\" /></noteRows></sound>";
    auto dirty = importOfficialSynthPresetXml(dirtyPreset);
    CHECK_TRUE(dirty.has_value());
    CHECK_TRUE(hasDiag(dirty->diagnostics, DiagnosticCode::IgnoredPresetNoteData));
}

TEST(CorePersistenceOfficialXml, CommunityFieldsEmitExplicitDiagnosticsWithoutSilentMutation) {
    const auto xml = readFixture("song_community_130_diagnostics.xml");
    auto imported = importOfficialSongXml(xml);
    CHECK_TRUE(imported.has_value());
    CHECK_TRUE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedCommunityFirmware));
    CHECK_TRUE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedCommunityTag));
    CHECK_TRUE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedCommunityNoteFormat));
    CHECK_TRUE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedConditionByte));

    // Only the valid 4.x Always note (pos=0) is imported; the unsupported 0x40 condition note is skipped,
    // never silently mutated to Always!
    const auto& clip = std::get<SynthClip>(imported->project.tracks()[0].clips()[0]).clip;
    CHECK_EQUAL(1u, clip.notes().size());
    CHECK_EQUAL(0u, clip.notes()[0].onset().value());
}

TEST(CorePersistenceOfficialXml, RejectsMalformedXmlAndWrongRootAtomically) {
    CHECK_FALSE(importOfficialSongXml("<song><unclosed>").has_value());
    auto wrongRoot = importOfficialSongXml("<sound name=\"NotASong\" />");
    CHECK_FALSE(wrongRoot.has_value());
    CHECK_TRUE(wrongRoot.error() == ImportError::UnexpectedRootElement);

    auto badHex = importOfficialSongXml(
        "<song><instruments><sound name=\"S\" /></instruments><sessionClips>"
        "<instrumentClip length=\"24\" section=\"0\" instrumentPresetName=\"S\">"
        "<noteRows><noteRow y=\"60\" noteDataWithLift=\"0x1234\" /></noteRows>"
        "</instrumentClip></sessionClips></song>");
    CHECK_FALSE(badHex.has_value());
    CHECK_TRUE(badHex.error() == ImportError::InvalidNoteHex);

    // Unterminated trailing comment and PI must be rejected as MalformedXml
    auto badComment = importOfficialSynthPresetXml("<sound name=\"A\" /><!-- unterminated");
    CHECK_FALSE(badComment.has_value());
    CHECK_TRUE(badComment.error() == ImportError::MalformedXml);

    auto badPi = importOfficialSynthPresetXml("<sound name=\"A\" /><?unterminated");
    CHECK_FALSE(badPi.has_value());
    CHECK_TRUE(badPi.error() == ImportError::MalformedXml);

    // numRepeats > UINT16_MAX must be rejected rather than silently truncated to 0
    auto badRepeats = importOfficialSongXml(
        "<song><instruments><sound name=\"S\" /></instruments>"
        "<sections><section id=\"0\" numRepeats=\"65536\" /></sections></song>");
    CHECK_FALSE(badRepeats.has_value());
    CHECK_TRUE(badRepeats.error() == ImportError::InvalidAttributeValue);

    // Non-numeric KitRow y must be rejected with InvalidAttributeValue
    auto badKitY = importOfficialSongXml(
        "<song><instruments><kit name=\"K\" /></instruments><sessionClips>"
        "<instrumentClip length=\"24\" section=\"0\" instrumentPresetName=\"K\">"
        "<noteRows><noteRow y=\"abc\" length=\"24\" /></noteRows>"
        "</instrumentClip></sessionClips></song>");
    CHECK_FALSE(badKitY.has_value());
    CHECK_TRUE(badKitY.error() == ImportError::InvalidAttributeValue);
}

TEST(CorePersistenceOfficialXml, DecodesXmlEntitiesAndDistinguishesOfficialRcFirmware) {
    const std::string xml =
        "<song firmwareVersion=\"4.1.4-rc1\">"
        "<instruments><sound name=\"Bass &amp; &quot;Lead&quot;\" /></instruments>"
        "<sessionClips>"
        "<instrumentClip length=\"24\" section=\"0\" instrumentPresetName=\"Bass &amp; &quot;Lead&quot;\">"
        "<noteRows><noteRow y=\"60\" noteDataWithLift=\"0x0000000000000006644014\" /></noteRows>"
        "</instrumentClip></sessionClips></song>";
    auto imported = importOfficialSongXml(xml);
    CHECK_TRUE(imported.has_value());
    CHECK_EQUAL(std::string("Bass & \"Lead\""), imported->trackPatches[0].name);
    CHECK_FALSE(hasDiag(imported->diagnostics, DiagnosticCode::UnsupportedCommunityFirmware));

    // Malformed entity rejected
    auto badEnt = importOfficialSynthPresetXml("<sound name=\"Bad &unknown;\" />");
    CHECK_FALSE(badEnt.has_value());
    CHECK_TRUE(badEnt.error() == ImportError::MalformedXml);
}
