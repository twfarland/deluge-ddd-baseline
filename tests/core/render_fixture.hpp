// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "synthesis.hpp"
#include "performance_fixture.hpp"
namespace render_fixture {
using namespace performance_fixture;
using namespace deluge::core::audio;
inline SampleFrame frame(std::uint64_t n) { return *SampleFrame::create(n); }
inline SinePatch patch(unsigned a=2, unsigned d=2, unsigned s=500, unsigned r=3, unsigned g=1000) {
    return {*AttackFrames::create(a),*DecayFrames::create(d),*SustainMilli::create(s),*ReleaseFrames::create(r),*MasterGainMilli::create(g)};
}
inline Renderer renderer(SinePatch p=patch(), std::uint64_t origin=0, unsigned rate=8000) {
    return Renderer::empty(*SampleRate::create(rate),p,frame(origin));
}
inline SampleEvent event(std::uint64_t t, EventKind k=EventKind::On, unsigned id=1, int pitch=69, unsigned velocity=127) {
    return {frame(t), k, {activation(),*NoteId::create(id),tick(0)},*Pitch::create(pitch),*Velocity::create(velocity)};
}
inline auto render(const Renderer& r, std::uint64_t end, std::span<const SampleEvent> e={}, RenderLimits l={1000,8,20}) {
    return renderBlock(r,r.cursor(),frame(end),e,l);
}
}
