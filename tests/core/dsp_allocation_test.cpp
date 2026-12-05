// SPDX-License-Identifier: GPL-3.0-or-later
#include "CppUTest/TestHarness.h"

#include "allocation_observer.hpp"
#include "legacy_voice_engine.hpp"

#include <array>

TEST_GROUP(T026_LegacyDspAllocation) {};

TEST(T026_LegacyDspAllocation, SteadyStateRenderBlockPerformsZeroHeapAllocations) {
    using namespace deluge::core;
    using namespace deluge::audio;
    using namespace deluge::adapters::dsp;

    const auto rate = SampleRate::create(44100).value();
    const auto patch = PatchDefinition::create(
        Waveform::Saw, EnvelopeSpec{16, 32, 0.7f, 48},
        FilterSpec{FilterKind::LowPassSvf, 0.65f, 0.15f}, 0.5f).value();

    auto eng = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 8).value();

    const std::array<SampleEvent, 2> events = {
        SampleEvent{SampleFrame::create(0).value(), EventKind::On,
                    {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                    Pitch::create(60).value(), Velocity::create(100).value()},
        SampleEvent{SampleFrame::create(64).value(), EventKind::Off,
                    {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                    Pitch::create(60).value(), Velocity::create(100).value()},
    };

    std::array<float, 128> monoOut{};
    std::array<std::int32_t, 128> q31Out{};

    bool r1Ok = false;
    bool r2Ok = false;
    std::size_t allocs1 = 0;
    std::size_t allocs2 = 0;

    {
        allocation_observer::Scope guard(1); // Fail on 1st allocation if any occurs.
        auto r1 = eng.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(128).value(), events, monoOut);
        r1Ok = r1.has_value();
        allocs1 = allocation_observer::observed;
    }

    {
        allocation_observer::Scope guard(1);
        auto r2 = eng.renderBlockQ31(SampleFrame::create(128).value(), SampleFrame::create(256).value(), {}, q31Out);
        r2Ok = r2.has_value();
        allocs2 = allocation_observer::observed;
    }

    CHECK_TRUE(r1Ok);
    CHECK_EQUAL(0U, allocs1);
    CHECK_TRUE(r2Ok);
    CHECK_EQUAL(0U, allocs2);
}
