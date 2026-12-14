// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fm_wavetable_engine.hpp"
#include "official_voice_engine.hpp"
#include "official_xml_importer.hpp"
#include "song_hydrator.hpp"
#include "subtractive_engine.hpp"
#include <cstdint>
#include <expected>

namespace deluge::adapters::platform::detail {

void hydrateTrackFxAndSidechain(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    std::uint16_t bpm,
    HydratedTrackSlot& slot);

void hydrateTrackAutomation(
    const persistence::ImportedPatchSummary& patch,
    HydratedTrackSlot& slot);

std::expected<audio::official::OfficialVoiceEngine, ShellError> buildOfficialVoiceEngine(
    const persistence::ImportedPatchSummary& patch,
    core::SampleRate sampleRate,
    core::SampleFrame origin,
    std::uint16_t bpm,
    bool isFm);

} // namespace deluge::adapters::platform::detail
