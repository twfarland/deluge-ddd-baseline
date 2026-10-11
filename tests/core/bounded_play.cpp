// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance_fixture.hpp"
#include <iostream>
using namespace performance_fixture;
namespace {
// Application-owned recording capacity, arranged before scheduling. Draining is
// an explicit shell action. This demonstrates backpressure, not sink failure rollback.
struct RecordingSink {
    static constexpr std::size_t capacity = 2;
    std::vector<TimedEvent> pending;
    std::vector<TimedEvent> recorded;
    RecordingSink() { pending.reserve(capacity); recorded.reserve(6); }
    std::size_t available() const { return capacity - pending.size(); }
    bool accept(const ScheduledBatch& batch) {
        if (batch.events.size() > available()) return false;
        append(pending,batch.events);
        return true;
    }
    void drain() { append(recorded,pending); pending.clear(); }
};
}
int main() {
    const std::array notes{note(1,0,8)}; const auto c=clip(notes);
    auto p=player(c); RecordingSink sink;
    const auto initial=p.state();
    auto blocked=p.scheduleBounded(tick(0),tick(17),{}, {sink.available(),1,3});
    if (blocked || blocked.error()!=PlaybackError::EventLimit || p.state()!=initial ||
        !sink.pending.empty() || !sink.recorded.empty()) return 1;
    // Explicit contiguous prefix; no implicit truncation or hidden limit increase.
    auto prefix=p.scheduleBounded(tick(0),tick(8),{}, {sink.available(),1,1});
    if (!prefix || !sink.accept(*prefix) || sink.available()!=1) return 2;
    const auto at8=p.state(); const auto pending=sink.pending;
    auto again=p.scheduleBounded(tick(8),tick(9),{}, {sink.available(),1,1});
    if (again || again.error()!=PlaybackError::EventLimit || p.state()!=at8 || sink.pending!=pending) return 3;
    sink.drain(); // refill remaining slots, then retry the same cursor/window
    auto next=p.scheduleBounded(tick(8),tick(9),{}, {sink.available(),1,1});
    if (!next || !sink.accept(*next) || sink.available()!=0) return 4;
    sink.drain();
    auto last=p.scheduleBounded(tick(9),tick(17),{}, {sink.available(),1,1});
    if (!last || !sink.accept(*last)) return 5;
    sink.drain();
    auto reference=player(c);
    auto unlimited=reference.schedule(tick(0),tick(17));
    if (!unlimited || sink.recorded!=*unlimited || p.state()!=reference.state()) return 6;
    // Stop is separately owned/unbounded; the shell explicitly reserves its one Off.
    auto stop=p.stop(tick(17));
    if (!stop || stop->size()!=1 || !sink.accept(ScheduledBatch{*stop,0})) return 7;
    sink.drain();
    const std::vector want{expected(0,EventKind::On,1,0),expected(8,EventKind::Off,1,0),
        expected(8,EventKind::On,1,8),expected(16,EventKind::Off,1,8),
        expected(16,EventKind::On,1,16),expected(17,EventKind::Off,1,16)};
    const auto final=p.state();
    if (sink.recorded!=want || !sink.pending.empty() || final.active || !final.sounding.empty() ||
        final.cursor!=tick(17) || final.origin!=tick(0) || final.activation!=activation() ||
        final.history!=ConditionHistory{} || final.nextOnsets!=std::vector<std::optional<AbsoluteTick>>(1) ||
        p.snapshot()!=c) {
        std::cerr << "CoreBoundedPlay trace/state mismatch\n";
        return 8;
    }
    std::cout << "CoreBoundedPlay: blocked/prefix/drain/refill/retry matched 6 events and stopped state\n";
    return 0;
}
