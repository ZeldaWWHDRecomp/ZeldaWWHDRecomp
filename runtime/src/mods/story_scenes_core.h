// Host-side scene lifecycle. No guest pointers or game save bits are stored here.
#pragma once
#include <string>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <utility>
#include <algorithm>
#include <deque>
#include <optional>

namespace story_scenes {
// An area trigger with "again" (ManifestScene::again): a scene that fired may fire again once Link is outside
// its area by this margin, so standing at the edge doesn't start it over and over.
inline constexpr float kAreaAgainMargin=60.f;
inline bool area_rearmed(float distance_squared,float radius){const float r=radius+kAreaAgainMargin;return distance_squared>r*r;}
enum class StopReason { Finished, Skipped, Aborted, StateLoaded, Interrupted, Failed, TimedOut };
// Waiting: a message box is open for the player to read (a say, a choice, a demo's message): the step's clock stands
// still, so a slow reader never runs its deadline out (the game's own events wait on an open box for as long as it takes)
enum class StepResult { Running, Complete, Failed, Waiting };
struct Timing { unsigned frames = 0; bool terminal = false; std::vector<size_t> successors{}; };
// Explicit edges form a forward DAG. All declared steps must be reachable and all
// paths must end, so an unselected branch can never hide a dead end or overlong path.
inline bool valid_graph(const std::vector<Timing>& steps) {
    if(steps.empty()||steps.size()>64)return false;
    std::vector<unsigned> longest(steps.size());std::vector<bool> reachable(steps.size());reachable[0]=true;
    for(size_t n=steps.size();n-->0;){const auto& step=steps[n];
        if(step.terminal){if(!step.successors.empty()||step.frames>18000)return false;longest[n]=step.frames;continue;}
        if(!step.frames||step.frames>18000||step.successors.size()>2)return false;
        const auto edges=step.successors.empty()?std::vector<size_t>{n+1}:step.successors;
        if(edges.size()==2&&edges[0]==edges[1])return false;
        unsigned remaining=0;for(size_t next:edges){if(next<=n||next>=steps.size())return false;remaining=std::max(remaining,longest[next]);}
        if(remaining>18000-step.frames)return false;longest[n]=step.frames+remaining;
    }
    for(size_t n=0;n<steps.size();++n)if(reachable[n]&&!steps[n].terminal){if(steps[n].successors.empty())reachable[n+1]=true;else for(size_t next:steps[n].successors)reachable[next]=true;}
    return std::all_of(reachable.begin(),reachable.end(),[](bool b){return b;});
}

// What makes valid_graph refuse a scene (editor MCP gap 4: the editor names the step instead of one sentence for all).
// names[n]: the step's id or "" (step numbers count from 1). Empty when the graph is valid.
inline std::string graph_problem(const std::vector<Timing>& steps, const std::vector<std::string>& names = {}) {
    auto name = [&](size_t n) {
        std::string s = "step " + std::to_string(n + 1);
        if (n < names.size() && !names[n].empty()) s += " (" + names[n] + ")";
        return s;
    };
    if (steps.empty()) return "the scene has no steps";
    if (steps.size() > 64) return "the scene has more than 64 steps";
    std::vector<unsigned> longest(steps.size());
    for (size_t n = steps.size(); n-- > 0;) {
        const auto& step = steps[n];
        if (step.terminal) {
            if (!step.successors.empty()) return name(n) + " ends the scene but leads on";
            if (step.frames > 18000) return name(n) + " lasts more than 5 minutes";
            longest[n] = step.frames;
            continue;
        }
        if (!step.frames) return name(n) + " lasts no time";
        if (step.frames > 18000) return name(n) + " lasts more than 5 minutes";
        if (step.successors.size() > 2) return name(n) + " leads to more than two steps";
        const auto edges = step.successors.empty() ? std::vector<size_t>{n + 1} : step.successors;
        if (edges.size() == 2 && edges[0] == edges[1]) return name(n) + ": both answers lead to the same step";
        unsigned remaining = 0;
        for (size_t next : edges) {
            if (next >= steps.size()) return name(n) + " is the last step but doesn't end the scene (end it with an end step)";
            if (next <= n) return name(n) + " leads back to " + name(next) + ": a scene only goes forward";
            remaining = std::max(remaining, longest[next]);
        }
        if (remaining > 18000 - step.frames) return "the scene from " + name(n) + " on is longer than 5 minutes";
        longest[n] = step.frames + remaining;
    }
    std::vector<bool> reachable(steps.size());
    reachable[0] = true;
    for (size_t n = 0; n < steps.size(); ++n)
        if (reachable[n] && !steps[n].terminal) {
            if (steps[n].successors.empty()) reachable[n + 1] = true;
            else for (size_t next : steps[n].successors) reachable[next] = true;
        }
    for (size_t n = 0; n < steps.size(); ++n)
        if (!reachable[n]) {
            // the step before it: an end, a choice or a step with its own "next" don't go on to the step after them
            std::string before;
            if (n > 0) {
                const auto& prev = steps[n - 1];
                before = prev.terminal ? name(n - 1) + " ends the scene before it"
                                       : name(n - 1) + " goes on to " + name(prev.successors.empty() ? n : prev.successors[0]) +
                                             (prev.successors.size() > 1 ? " or " + name(prev.successors[1]) : std::string());
            }
            return name(n) + " can't be reached: no step leads to it" + (before.empty() ? std::string() : " (" + before + ")") +
                   "; let a step's next or a choice's answer name it";
        }
    return {};
}

// Values are immutable declaration indices, not actor pointers. Room/generation
// policy belongs to the native adapter; clear() drops every queued request on load.
class RequestQueue {
    std::deque<size_t> pending_;
public:
    bool push(size_t scene,std::optional<size_t> active={}){if(pending_.size()>=16||(active&&*active==scene)||std::find(pending_.begin(),pending_.end(),scene)!=pending_.end())return false;pending_.push_back(scene);return true;}
    std::optional<size_t> pop(){if(pending_.empty())return {};const size_t scene=pending_.front();pending_.pop_front();return scene;}
    std::optional<size_t> front()const{if(pending_.empty())return {};return pending_.front();}
    template<class Predicate> void discard(Predicate predicate){pending_.erase(std::remove_if(pending_.begin(),pending_.end(),predicate),pending_.end());}
    void clear(){pending_.clear();}
    size_t size()const{return pending_.size();}
};

// The owner must verify every effect before acquiring event ownership. The engine never treats
// an unimplemented effect as a successful step. release() must restore camera/control/message
// state for every stop reason, including a guest-memory generation change.
class Driver {
public:
    virtual ~Driver() = default;
    virtual bool acquire() = 0;
    virtual bool enter(size_t step) = 0;
    virtual StepResult update(size_t step, unsigned elapsed) = 0;
    virtual size_t successor(size_t step) { return step+1; } // chosen only after Complete; must match a validated edge
    virtual bool finish() = 0; // apply mod-owned end actions; never on abort/skip
    virtual void release(StopReason reason) = 0;
};

class Player {
public:
    Player() = default;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;
    bool start(std::vector<Timing> steps, Driver& driver, uint64_t generation, bool game_event_running) {
        if (active_ || stopping_ || game_event_running || steps.empty() || steps.size() > 64 || !steps.back().terminal) return false;
        const bool branched=std::any_of(steps.begin(),steps.end(),[](const Timing& t){return !t.successors.empty();});
        if(!branched)for(size_t i=0;i<steps.size();++i)if(steps[i].terminal!=(i+1==steps.size()))return false;
        if(!valid_graph(steps)||!driver.acquire())return false;
        steps_ = std::move(steps);
        driver_ = &driver;
        generation_ = generation;
        index_ = elapsed_ = total_ = 0;
        active_ = true;
        if (!driver_->enter(0)) stop(StopReason::Failed);
        return active_;
    }
    void tick(uint64_t generation, bool interrupted = false, bool skip = false) {
        if (!active_) return;
        if (generation != generation_) return stop(StopReason::StateLoaded);
        if (interrupted) return stop(StopReason::Interrupted);
        if (skip) return stop(StopReason::Skipped);
        const Timing& step = steps_[index_];
        if (step.terminal) {
            const bool ok = driver_->finish();
            return stop(ok ? StopReason::Finished : StopReason::Failed);
        }
        if (++total_ > 18000) return stop(StopReason::TimedOut);
        const StepResult result = driver_->update(index_, ++elapsed_);
        if(!active_)return; // callbacks may abort their scene
        if (result == StepResult::Failed) return stop(StopReason::Failed);
        if (result == StepResult::Waiting) { --elapsed_; --total_; return; }  // the player reads: no time passes for the scene
        // Durations are deadlines: dialogue/movement that fails to complete aborts instead of
        // advancing and silently applying its rewards (a box the player still reads is Waiting, not counted).
        // A wait backend completes at its duration.
        if (result == StepResult::Running) {
            if (elapsed_ >= step.frames) stop(StopReason::TimedOut);
            return;
        }
        const size_t next=driver_->successor(index_);
        if(!active_)return;
        const bool allowed=step.successors.empty()?next==index_+1:std::find(step.successors.begin(),step.successors.end(),next)!=step.successors.end();
        if(!allowed||next>=steps_.size())return stop(StopReason::Failed);
        index_=next;
        elapsed_ = 0;
        if (!driver_->enter(index_)) stop(StopReason::Failed);
    }
    void stop(StopReason reason = StopReason::Aborted) {
        if (!active_) return;
        active_ = false;
        Driver* driver = driver_;
        driver_ = nullptr;
        last_ = reason;
        stopping_=true;driver->release(reason);stopping_=false;
        steps_.clear();
    }
    bool active() const { return active_; }
    size_t step() const { return index_; }
    unsigned elapsed() const { return elapsed_; }
private:
    std::vector<Timing> steps_;
    Driver* driver_ = nullptr;
    uint64_t generation_ = 0;
    size_t index_ = 0;
    unsigned elapsed_ = 0, total_ = 0;
    bool active_ = false,stopping_=false;
    StopReason last_ = StopReason::Aborted;
};
} // namespace story_scenes
