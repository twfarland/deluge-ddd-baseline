// SPDX-License-Identifier: GPL-3.0-or-later
#include "handoff.hpp"
#include "performance_fixture.hpp"
#include <iostream>
#include <memory>
#include <optional>
#include <type_traits>
using namespace performance_fixture;
namespace {
// Particular single-threaded recording sink, not a generic transaction. Every
// slot exists before offer; preflight refuses before writing; all subsequent
// value assignments are nonthrowing and no callbacks/devices run in the loop.
class RecordingSink final {
public:
    void available(std::size_t n) noexcept { allowance_=n; }
    bool offer(std::span<const TimedEvent> batch) noexcept {
        if (batch.size()>allowance_ || batch.size()>slots_.size()-used_) return false;
        for (const auto& e : batch) slots_[used_++]=e;
        allowance_-=batch.size();
        return true;
    }
    std::size_t size() const noexcept { return used_; }
    bool operator==(const RecordingSink&) const = default;
    bool equals(std::span<const TimedEvent> want) const noexcept {
        if (used_!=want.size()) return false;
        for (std::size_t i=0;i<used_;++i) if (slots_[i]!=want[i]) return false;
        return true;
    }
private:
    std::array<std::optional<TimedEvent>,6> slots_{};
    std::size_t used_=0, allowance_=0;
};
static_assert(std::is_nothrow_assignable_v<std::optional<TimedEvent>&,const TimedEvent&>);
static_assert(noexcept(std::declval<std::unique_ptr<ClipPlayer>&>().swap(
    std::declval<std::unique_ptr<ClipPlayer>&>())));
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}
int main() {
    try {
        const std::array notes{note(1,0,1,60,FreshPercent{*Percent::create(50)}),
            drone(2)};
        const auto c=clip(notes); const std::array script{0,19,0};
        auto current=std::make_unique<ClipPlayer>(player(c)); RecordingSink sink;
        std::size_t offset=0; const auto initial=current->state(); const auto* owner=current.get();
        auto plan=prepareBoundedPlayback(*current,tick(0),tick(8),script,{3,2,2});
        require(plan.has_value(),"prepare initial");
        require(current->state()==initial && current->snapshot()==c,"preparation mutated input");
        require(plan->ticketsConsumed()==1,"first probabilistic draw");
        // All possibly throwing copying/construction happens BEFORE the offer.
        auto checked=adoptPreparedPlayback(*current,*plan); require(checked.has_value(),"validate initial");
        auto replacement=std::make_unique<ClipPlayer>(*checked); auto batch=plan->batch();
        sink.available(2); const auto beforeOffer=sink;
        require(!sink.offer(batch.events),"expected atomic refusal");
        require(sink==beforeOffer && sink.size()==0 && current.get()==owner && current->state()==initial && offset==0,
                "refusal changed sink/player/script");
        // Retry the SAME plan after correcting shell availability. No automatic
        // replay is appropriate for a sink with ambiguous/partial acceptance.
        auto retry=adoptPreparedPlayback(*current,*plan); require(retry.has_value(),"retry validate");
        auto retryOwner=std::make_unique<ClipPlayer>(*retry); auto retryBatch=plan->batch();
        require(retryOwner->state()==replacement->state() && retryBatch.events==batch.events,"retry differs");
        sink.available(3); require(sink.offer(retryBatch.events),"retry offer");
        current.swap(retryOwner); offset+=retryBatch.ticketsConsumed; // nonthrowing exclusive adoption
        require(offset==1 && sink.size()==3 && current.get()!=owner,"first adoption");
        auto stale=adoptPreparedPlayback(*current,*plan);
        require(!stale && stale.error()==AdoptionError::StaleRuntime,"old plan replay not stale");
        auto later=prepareBoundedPlayback(*current,tick(8),tick(17),std::span(script).subspan(offset),{1,2,2});
        require(later.has_value(),"prepare later");
        auto laterChecked=adoptPreparedPlayback(*current,*later); require(laterChecked.has_value(),"validate later");
        auto laterOwner=std::make_unique<ClipPlayer>(*laterChecked); auto laterBatch=later->batch();
        sink.available(1); require(sink.offer(laterBatch.events),"offer later");
        current.swap(laterOwner); offset+=laterBatch.ticketsConsumed;
        require(offset==3 && sink.size()==4,"later script or output");
        auto direct=player(c); auto all=direct.schedule(tick(0),tick(17),script);
        require(all.has_value() && all->ticketsConsumed==offset && current->state()==direct.state(),"direct equivalence");
        auto running=current->state();
        require(running.activation==activation() && running.origin==tick(0) && running.cursor==tick(17) &&
                running.active && running.nextOnsets==(std::vector<std::optional<AbsoluteTick>>{tick(24),std::nullopt}) &&
                running.sounding.size()==2 && current->snapshot()==c,"running phase/pending/snapshot");
        ConditionHistory history{}; history[9]=HistoryOutcome{true,tick(16)};
        require(running.history==history,"running full history");
        // Stop is separately prearranged, not certified bounded by scheduling.
        auto stoppedOwner=std::make_unique<ClipPlayer>(*current);
        auto stop=stoppedOwner->stop(tick(17)); require(stop.has_value(),"stop proposal");
        sink.available(2); require(sink.offer(*stop),"stop offer"); current.swap(stoppedOwner);
        const std::array want{expected(0,EventKind::On,1,0),expected(0,EventKind::On,2,0,72),
            expected(1,EventKind::Off,1,0),expected(16,EventKind::On,1,16),
            expected(17,EventKind::Off,1,16),expected(17,EventKind::Off,2,0,72)};
        require(sink.equals(want),"full identity/pitch/velocity trace");
        auto stopped=running; stopped.active=false; stopped.sounding.clear();
        for (auto& head : stopped.nextOnsets) head.reset();
        stopped.history={};
        require(current->state()==stopped && current->snapshot()==c && offset==3 && script==(std::array{0,19,0}),
                "complete stopped state/snapshot/script");
        std::cout<<"CoreHandoffPlay: atomic refusal/retry, six exact events, three tickets, complete final state\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
