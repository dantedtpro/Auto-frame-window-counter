#include "Learning.hpp"
#include <limits>
#include "Session.hpp"
#include "Pathfinder.hpp"
#include "ExactState.hpp"

using namespace geode::prelude;

namespace afw {
namespace {
using route::Clock;
using route::Events;

template<class P> bool dashing(P* p) {
    if constexpr(requires { p->m_isDashing; }) return p->m_isDashing;
    else return false;
}
template<class P> bool stable(P* p) {
    return !dashing(p) && !p->m_wasTeleported && !p->m_isOnSlope && !p->m_wasOnSlope;
}
struct Motion {
    float x=0,y=0;
    double vy=0;
    int flags=0;
    double gravity=0,size=0,speed=0;
    bool operator==(Motion const&) const = default;
};
template<class P> Motion motion(P* p) {
    int flags=p->m_isShip | (p->m_isDart<<1) | (p->m_isSwing<<2) |
        (p->m_isRobot<<3) | (p->m_isSpider<<4) | (p->m_isBall<<5) |
        (p->m_isBird<<6) | (p->m_isUpsideDown<<7) | (dashing(p)<<8) |
        (p->m_isOnSlope<<9) | (p->m_isOnGround<<10);
    Motion m{p->getPositionX(),p->getPositionY(),double(p->m_yVelocity),flags};
    if constexpr(requires {double(p->m_gravity);})m.gravity=double(p->m_gravity);
    if constexpr(requires {double(p->m_vehicleSize);})m.size=double(p->m_vehicleSize);
    if constexpr(requires {double(p->m_playerSpeed);})m.speed=double(p->m_playerSpeed);
    else if constexpr(requires {double(p->m_speedMultiplier);})m.speed=double(p->m_speedMultiplier);
    return m;
}
struct RouteFrame {
    int tick;
    bool dual;
    Motion a,b;
    bool operator==(RouteFrame const&) const = default;
};

struct Anchor {
    Ref<CheckpointObject> checkpoint;
    tc::PlayerState player[2];
    Motion pose[2];
    int tick=0;
    Events prefix;
    std::array<route::Flight,2> flight;
    std::array<int,2> ground{};
    bool dual=false;
    bool onApproach(Events const& e) const {
        if(prefix.size()>e.size() || (prefix.size()<e.size() && e[prefix.size()]<=tick)) return false;
        for(auto i=prefix.size();i-->0;)
            if(prefix[i]!=2*e[i]) return false;
        return true;
    }
    bool matches(std::vector<Input> const& queue) const {
        if(prefix.size()>queue.size() || (prefix.size()<queue.size() && queue[prefix.size()].time<=tick)) return false;
        for(auto i=prefix.size();i-->0;)
            if(prefix[i]!=2*int(queue[i].time)+int(!queue[i].p1)) return false;
        return true;
    }
};
// Each repair keeps its original suffix and the exact other input lane.
// Store compact edits, not dozens of copies of a long macro.
struct Repair {
    Events base,other;
    bool second=false;
    std::size_t edge=0;
    struct Edit {std::size_t start,count; int delta;};
    std::vector<Edit> edits;
};
struct Job {
    reach::Portfolio portfolio;
    int sampledAt=-1, submittedTrial=-100;
    bool proposed=false,awaitingField=false;
    std::deque<Repair> repairs;
    bool repairing=false;
    bool blankDualTried=false;
    int peakFailureEdge[2]{-1,-1};
    std::string mismatch,detail,phaseAtFailure;
    int problemEdge=-1,problemShift=0;
    bool controlP2=false;
    char const* phase() const {
        if(verify) return verify==1?"Verification 1":"Verification 2";
        if(tolerance.active()) return segmentDeath?"Section timing":"Timing";
        return qualifying?"Qualification":repairing?"Local repair":"Search";
    }
    route::Live live;
    route::Planner planner, partner;
    bool independent=false, second=false, lostSecond=false;
    int transition=-1;
    int obstacle=0;
    std::set<int> obstacles;
    std::array<int,2> ground{}, triedGround{};
    int segmentDeath=0,segmentThrough=0,segmentTransition=-1;
    bool segmentAir=false;
    int lastCollision=0, repetitions=0;
    int pairTick=0, jointCursor=0;
    // A shared obstacle may require two independent inputs before
    // either lane survives longer. Keep this scan separate from both
    // single-lane beams, with a new origin at each improved frontier.
    bool pairedAttempt=false;
    bool pairedInput() {
        if(pairTick<8 || planner.check || partner.check) return false;
        int pitch=extreme?3:5;
        int cells=std::min(195/pitch,(pairTick+1)/pitch);
        for(int tries=0;tries<8 && jointCursor<cells*cells;++tries) {
            int k=jointCursor++;
            int stride=std::max(1,cells*3/8);
            while(std::gcd(stride,cells)!=1) ++stride;
            int a=((k%cells)*stride+5)%cells;
            int row=k/cells;
            int b=(a+(row%2?1:-1)*((row+1)/2))%cells;
            if(b<0) b+=cells;
            auto lane=[&](int who,int slot) {
                int at=pairTick-(pitch+1)/2-slot*pitch;
                auto const& base=pairBest[who];
                auto end=std::upper_bound(base.begin(),base.end(),at-route::minEdge);
                auto n=std::size_t(end-base.begin())&~std::size_t{1};
                Events e(base.begin(),base.begin()+n);
                e.push_back(at);e.push_back(at+14+(k+who*3)%11);
                return e;
            };
            auto u=lane(0,a),v=lane(1,b);
            if(!route::human(u) || !route::human(v)) continue;
            if(second) std::swap(u,v);
            planner.otherTrack(v);
            if(!planner.accept(std::move(u))) {
                planner.otherTrack(partner.current);
                continue;
            }
            partner.current=std::move(v);
            planner.edit=-1;
            pairedAttempt=true;
            return true;
        }
        return false;
    }
    std::array<Events,2> pairBest;
    // A collision names the affected player, which may not be the
    // controller that caused it. Keep both timelines of the best approach.
    void rememberPair(int at) {
        if(at<=pairTick) return;
        pairTick=at;jointCursor=0;
        pairBest[second]=planner.current;
        pairBest[!second]=partner.current;
        for(auto& lane:pairBest)
            lane.erase(std::lower_bound(lane.begin(),lane.end(),at),lane.end());
    }
    // Independent controls are recorded as the actual handleButton channels.
    // Try the other channel on a plateau without swapping the exported events.
    bool channel(bool lost,int at) {
        if(std::abs(at-lastCollision)>4) {lastCollision=at; repetitions=0;}
        ++repetitions;
        return lost ^ ((repetitions/8)%2!=0);
    }
    std::vector<Events> otherSeeds;
    std::vector<RouteFrame> trace;
    std::size_t compared=0;
    bool diverged=false;
    int mismatchTick=0;
    void select(bool p2) {
        if(!independent || second==p2) return;
        std::swap(planner,partner);
        seeds.swap(otherSeeds);
        second=p2;
        planner.otherTrack(partner.current);
    }
    route::Tolerance tolerance;
    route::TimingCache timings;
    int patched=-1;
    bool timingProof(bool save) {
        auto const& a=second?partner.current:planner.current;
        auto const& b=second?planner.current:partner.current;
        // Never claim survival through the unused tail of an update.
        int through=tolerance.until();
        if(save) {timings.remember(a,b,through);return true;}
        return timings.known(a,b,through);
    }
    std::array<route::Flight,2> flight;
    std::vector<Events> seeds;
    Events suggestion,origin;
    Events pressFallback;
    int flatTick=-1;
    int suggestedAt=0,trialAt=0;
    std::vector<Anchor> anchors;
    Clock::time_point start,verifyStart,timingStart;
    std::size_t timingSkipped=0;
    std::size_t timingTotal() const {
        return tolerance.base.size()+(independent?partner.current.size():0);
    }
    std::size_t timingDone() const {
        return tolerance.index+(second?partner.current.size():0);
    }
    route::Trend trend;
    // Wall clock protection independent of attempt counters. Time portals
    // and loops can keep advancing ticks while the route never gets farther.
    Clock::time_point lastGain;
    std::size_t timingBest[2]{};
    int verifiedThrough[2]{};
    bool recovering=false;
    void gained() {lastGain=Clock::now(); recovering=false;}
    double stagnant() const {return std::chrono::duration<double>(Clock::now()-lastGain).count();}
    int lastAnchor=0;
    int previousTick=0, idle=0, recoveries=0, trials=0;
    long long simulated=0;
    double elapsed() const {return std::chrono::duration<double>(Clock::now()-start).count();}
    enum class Pending {None, Search, Other, Timing};
    Pending pending=Pending::None;
    int failures=0, frontier=0, lastProblem=0, lastMotion=0;
    float localBest=-1.f;
    bool problemP2=false;
    int collisionID=0,problemID=0;
    char const* reason="No candidate met the input constraints";
    void problem(char const* why,int at) {
        reason=why; lastProblem=at; problemP2=lostSecond; problemID=collisionID;
        phaseAtFailure=phase();
        controlP2=independent && (tolerance.active()?second:lostSecond);
        auto const& lane=controlP2==second?planner.current:partner.current;
        problemEdge=tolerance.active()?int(tolerance.index):
            int(std::upper_bound(lane.begin(),lane.end(),at)-lane.begin())-1;
        problemShift=tolerance.active()?route::Tolerance::offsets[tolerance.variant]:0;
        if(verify && problemEdge>peakFailureEdge[controlP2]) {
            peakFailureEdge[controlP2]=problemEdge;
            gained();
        }
        detail=mismatch;
        ++failures;
    }
    // A checkpoint finish is always replayed from spawn. Keep that
    // independent trace across timing tests only for the identical queue.
    bool finishCaptured=false;
    bool qualifying=false,qualified=false,reusedProof=false;
    Events proofP1,proofP2;
    bool extreme=false;
    int retries=0;
    bool reachedFinish=false,everFinished=false;
    int repairTick=0,lastLoggedRepair=-1;
    int verify=0, finishTick=0, anchorTick=0, maxTick=0;
    bool flat=false, checkpoints=false, fromStart=false;
    float best=0,lastGainFraction=0;
} job;

Events seed(Run const& run,bool center,bool second=false) {
    Events out;
    auto const& results=state().results;
    for(auto const& input:run.inputs) {
        if(input.p1==second) continue;
        if(input.button!=1 || !std::isfinite(input.time) ||
           input.time<0 || input.time>1.e8 || input.down!=(out.size()%2==0)) continue;
        // A damaged record is never allowed to reverse the rest of the lane.
        if(!out.empty() && std::lround(input.time)<out.back() && !center) continue;
        double t=input.time;
        if(center) {
            auto it=std::lower_bound(results.begin(),results.end(),t,
                [](Result const& r,double x){return r.time<x;});
            for(;it!=results.end() && it->time==t;++it) {
                if(it->p1!=input.p1 || it->down!=input.down || !it->valid() || it->stale || !it->tag.empty()) continue;
                t+=(it->late-it->early)*.5;
                break;
            }
        }
        int at=std::max(1,int(std::lround(t)));
        out.push_back(at);
    }
    return out;
}

void launchRoute(PlayLayer* pl) {
    learningReset();
    auto& s=state();
    auto& p=job.planner;
    ++p.trials;
    ++job.trials;
    job.portfolio.resetSamples();
    // The first supplied guide also starts at spawn. Its trace is usable
    // only after native completion and exact equality after all probes.
    if(job.trials==1 && !p.current.empty() && !job.verify && !job.tolerance.active())
        job.qualifying=true;
    if(job.live.enabled) job.live.begin(job.trials);
    job.lastMotion=0;
    job.localBest=-1.f;
    job.ground={};
    job.previousTick=job.idle=0;
    job.finishCaptured=false;
    job.flatTick=-1;
    job.flat=job.lostSecond=false;
    job.collisionID=0;
    job.transition=-1;
    if(job.qualifying || job.verify==1) job.trace.clear();
    job.mismatch.clear();job.compared=0; job.diverged=false; job.mismatchTick=0;
    job.flight[0]=job.flight[1]={};
    job.anchorTick=job.lastAnchor=0;
    if(job.independent) {
        auto const& first=job.second?job.partner.current:p.current;
        auto const& second=job.second?p.current:job.partner.current;
        s.queue.clear();
        s.queue.reserve(first.size()+second.size());
        for(std::size_t i=0,j=0;i<first.size() || j<second.size();) {
            bool one=j==second.size() || (i<first.size() && first[i]<=second[j]);
            auto& k=one?i:j;
            s.queue.push_back({double((one?first:second)[k]),1,one,k%2==0});
            ++k;
        }
    } else if(job.tolerance.active() && job.patched>=0 && !job.verify &&
              s.queue.size()==p.current.size() && std::size_t(job.patched)<p.current.size()) {
        // Only the previously perturbed edge and the current edge can differ.
        for(auto i:{std::size_t(job.patched),job.tolerance.index})
            s.queue[i]={double(p.current[i]),1,true,i%2==0};
    } else {
        // Trial prefixes have already been injected. Reuse their queue storage.
        // Full verification always rebuilds input metadata from tick zero.
        if(job.verify || job.qualifying || p.trials==1) s.queue.clear();
        auto common=std::min(s.queue.size(),p.current.size());
        for(std::size_t i=0;i<common;++i)
            if(s.queue[i].time!=p.current[i]) {common=i; break;}
        s.queue.resize(common);
        s.queue.reserve(p.current.size());
        for(auto i=common;i<p.current.size();++i)
            s.queue.push_back({double(p.current[i]),1,true,i%2==0});
    }
    job.patched=job.tolerance.active()?int(job.tolerance.index):-1;
    if(!job.verify && !job.tolerance.active() && !job.recovering && job.stagnant()>=24.) {
        // Drop suspect anchors and try a fresh approach. Do not reuse a
        // failed prefix derived from a different checkpoint trajectory.
        job.recovering=true;
        job.anchors.clear();
        job.timings={};
        job.tolerance.passed=0;
        p.rejected.clear();
        job.fromStart=true;
    }
    if(job.verify || job.qualifying || !job.checkpoints || job.fromStart) {
        job.fromStart=false;
        return restart();
    }
    // Checkpoints can accelerate exploration only. The two final runs never use them.
    // Branches may have different prefixes at the same tick.
    auto& anchors=job.anchors;
    int limit=job.tolerance.active()?job.tolerance.base[job.tolerance.index]-(job.extreme?1:2):
        (p.check?p.horizon():std::numeric_limits<int>::max());
    auto end=std::lower_bound(anchors.begin(),anchors.end(),limit,
        [](Anchor const& a,int t){return a.tick<t;});
    while(end!=anchors.begin()) {
        auto it=--end;
        if(!it->matches(s.queue)) continue;
        // The search owns this reference. Never insert it into Practice.
        CheckpointObject* snapshot=it->checkpoint;
        s.loadedCheckpoint=nullptr;
        restart();
        s.resetting=true;
        pl->loadFromCheckpoint(snapshot);
        s.resetting=false;
        if(it->dual!=pl->m_gameState.m_isDualMode || !pl->m_player1 || !pl->m_player2 || !it->player[0].sameMode(pl->m_player1) ||
           (pl->m_gameState.m_isDualMode && !it->player[1].sameMode(pl->m_player2))) {
            job.anchors.clear();
            job.timings={};
            job.tolerance.passed=0;
            restart();
            return;
        }
        it->player[0].applyTo(pl->m_player1);
        if(pl->m_gameState.m_isDualMode) it->player[1].applyTo(pl->m_player2);
        if(motion(pl->m_player1)!=it->pose[0] || (it->dual && motion(pl->m_player2)!=it->pose[1])) {
            job.anchors.erase(it);
            job.timings={};
            job.tolerance.passed=0;
            restart();
            return;
        }
        job.flight=it->flight;
        job.ground=it->ground;
        job.previousTick=s.tick=job.lastAnchor=job.anchorTick=it->tick;
        job.lastMotion=s.tick;
        s.next=it->prefix.size();
        return;
    }
    restart();
}

std::string diagnosis() {
    auto input=job.problemEdge<0?std::string("before input"):
        fmt::format("{} #{} {} {:+d}t",job.controlP2?"P2":"P1",job.problemEdge/2+1,
            job.problemEdge%2?"release":"press",job.problemShift);
    auto hit=job.problemID?fmt::format(" object type {}",job.problemID):std::string{};
    return fmt::format("{} at tick {} / {} / hit {}{}: {} {}",
        job.phaseAtFailure,job.lastProblem,input,job.problemP2?"P2":"P1",hit,job.reason,job.detail);
}
void routeFailed(char const* status) {
    if(job.phaseAtFailure.empty()) job.problem("No remaining candidate",job.maxTick);
    auto msg=fmt::format("{}. Nothing saved.\n{}",status,diagnosis());
    geode::log::warn("Pathfinder: {} | trials {} | best {:.2f}% | last repair tick {}",
        msg,job.trials,job.best*100.,job.repairTick);
    stopBusy(msg.c_str());
}

void scheduleRepair(std::size_t edge,int direction) {
    auto& p=job.planner;
    if(edge>=p.current.size())return;
    Repair r{p.current,job.partner.current,job.second,edge,{}};
    auto press=edge&~std::size_t{1};
    auto add=[&](std::size_t start,std::size_t count,int delta) {
        if(start+count<=r.base.size()) r.edits.push_back({start,count,delta*direction});
    };
    for(int d:{1,-1,2,-2,3,-3,4,-4,5,-5,6,-6,8,-8}) {
        add(edge,1,d);
        add(press,2,d);
        if(press>=2 && r.base[press]-r.base[press-1]<=96) add(press-2,4,d);
        if(press+2<r.base.size() && r.base[press+2]-r.base[press+1]<=96) add(press,4,d);
        if(press && std::abs(d)<=3) add(press-1,2,d);
    }
    std::reverse(r.edits.begin(),r.edits.end());
    if(job.repairs.size()>=8)job.repairs.pop_front();
    job.repairs.push_back(std::move(r));
    job.repairTick=p.current[edge];
}

// Trigger a short independent search from an actually observed approach.
// A moving portal, skipped sample or checkpoint can shorten this history.
void predict(PlayLayer* pl,int impact,int player,bool opening=false) {
    auto& a=job.portfolio;
    bool target=job.independent && player;
    bool swap=job.second!=target;
    auto& active=swap?job.partner:job.planner;
    auto& other=swap?job.planner:job.partner;
    if(job.reachedFinish || job.verify || job.repairing || job.planner.check || active.check ||
       job.tolerance.active() || job.pairedAttempt || impact<12 ||
       (a.work && (a.work->done<2 || (a.scans!=a.requests && impact<=a.at+48))))return;
    if(!opening && (impact<active.furthest-8 ||
       (impact<=job.sampledAt+12 && a.trial-job.submittedTrial<48)))return;
    int bends=0;
    int from=opening?1:a.approach(player,impact,bends);
    auto& samples=a.past[player];
    for(int tick=from;tick<=impact-8;++tick){
        auto& entry=samples[tick%193];
        if(!entry.valid||entry.generation!=a.trial||entry.s.tick!=tick)continue;
        reach::Field f;
        f.start=entry.s;f.impact=impact;f.bends=bends;f.lane=target;
        // Measured landings can also occur on slopes or invisible ground
        // absent from the rectangular field. Keep them as timing hints.
        if(!opening && (entry.s.mode==0 || entry.s.mode==2 || entry.s.mode==5)){
            for(int j=tick+1;j<impact;++j){
                auto& now=samples[j%193];
                auto& prev=samples[(j-1)%193];
                if(now.generation!=a.trial || !now.valid || now.s.tick!=j ||
                   !now.s.ground || prev.s.ground || now.s.mode!=entry.s.mode)continue;
                int dt=j-tick;
                f.cues.push_back({reach::Cue::Landing,dt,dt+1,dt+2,0});
            }
        }
        if(!reachGeometry(pl,f) && f.cues.empty()){
            // Do not scan a decoration-only area on every failed branch.
            job.sampledAt=impact;
            job.submittedTrial=a.trial-40;
            return;
        }
        auto& e=active.current;
        if(!opening)a.calibrate(f,player,e);
        if(!f.cues.empty())f.original=e;
        f.prefix.assign(e.begin(),std::upper_bound(e.begin(),e.end(),tick));
        if(job.independent)f.partner=other.current;
        a.start(std::move(f));
        job.sampledAt=impact;job.submittedTrial=a.trial;
        return;
    }
}
bool portfolioTrial(PlayLayer* pl) {
    auto& a=job.portfolio;
    if(!a.work || job.reachedFinish || job.pairedAttempt)return false;
    if(!a.propose(job.planner,job.partner.current,job.second))return false;
    job.proposed=true;
    launchRoute(pl);
    return true;
}

void nextRoute(PlayLayer* pl,bool other=false) {
    auto& p=job.planner;
    job.repairing=false;job.awaitingField=false;
    // Resume the nearest complete branch before falling back to a beam
    // containing truncated prefixes. Bound generation per update.
    int budget=12;
    while(!job.repairs.empty()) {
        auto& r=job.repairs.back();
        job.select(r.second);
        if(job.independent && job.partner.current!=r.other) {
            job.partner.current=r.other;
            p.otherTrack(r.other);
        }
        if(r.edits.empty()) {
            p.push(r.base,r.base[r.edge]+1,false,0);
            job.repairs.pop_back();
            continue;
        }
        if(!budget--) {job.pending=Job::Pending::Search;return;}
        auto edit=r.edits.back();r.edits.pop_back();
        auto candidate=r.base;
        for(auto i=edit.start;i<edit.start+edit.count;++i)candidate[i]+=edit.delta;
        if(!p.accept(std::move(candidate))) continue;
        p.check=0;p.edit=-1;
        job.repairTick=r.base[r.edge];
        job.repairing=true;
        return launchRoute(pl);
    }
    // A completed candidate suppresses prediction only during its checks.
    // Once local alternatives run out the ordinary search needs workers again.
    if(job.reachedFinish && !job.verify && !job.tolerance.active()){
        job.reachedFinish=false;job.repairTick=0;
        job.portfolio.cancel();job.portfolio.work.reset();job.portfolio.ready.clear();
        job.sampledAt=-1;job.submittedTrial=job.portfolio.trial-48;
    }
    if(p.probe()) return launchRoute(pl);
    // Give a learned continuation one physical trial. Keep the parent
    // separate so a dead suggestion cannot displace the local search.
    if(!job.suggestion.empty() && !job.independent) {
        auto candidate=std::move(job.suggestion);
        job.suggestion.clear();
        if(job.suggestedAt>=p.furthest) {
            job.origin.swap(p.current);
            if(p.accept(std::move(candidate))) {
                job.trialAt=job.suggestedAt;
                p.edit=-1;
                return launchRoute(pl);
            }
            job.origin.swap(p.current);
        }
    }
    int remainingSeeds=8;
    while(!job.seeds.empty()) {
        if(!remainingSeeds--) {
            job.pending=other?Job::Pending::Other:Job::Pending::Search;
            return;
        }
        auto e=std::move(job.seeds.back());
        job.seeds.pop_back();
        p.edit=-1;
        if(p.accept(std::move(e))) return launchRoute(pl);
    }
    // Interleave suggestions with the independent native search even if
    // the model keeps predicting unusable branches.
    if(job.trials%3!=0 && portfolioTrial(pl))return;
    if(p.next(32)) return launchRoute(pl);
    if(p.yielded) {
        job.pending=other?Job::Pending::Other:Job::Pending::Search;
        return;
    }
    // Do not declare exhaustion just because the local beam is empty.
    // Cap generation per update and keep the very first retry independent
    // of any saved snapshot. Every result still needs timing and replay.
    bool firstPass=p.rescueAt!=p.jointAt;
    if(p.rescan(32)) {
        if(firstPass) job.fromStart=true;
        return launchRoute(pl);
    }
    if(p.yielded) {
        job.pending=other?Job::Pending::Other:Job::Pending::Search;
        return;
    }
    if(portfolioTrial(pl))return;
    auto& reachJob=job.portfolio;
    if(!job.reachedFinish && reachJob.work && reachJob.work->done<2 &&
       reachJob.work->field.lane==int(job.second)) {
        job.awaitingField=true;
        job.pending=other?Job::Pending::Other:Job::Pending::Search;
        return;
    }
    // In independent duals, exhausting one channel need not exhaust the
    // other. Preserve the event order and recheck both timing tracks.
    if(job.independent && !other) {
        job.select(!job.second);
        p.edit=-1;
        return nextRoute(pl,true);
    }
    routeFailed("No verified route after extended search");
}

void checkTiming(PlayLayer* pl,bool rejected=false) {
    auto& t=job.tolerance;
    auto& p=job.planner;
    bool segment=job.segmentDeath!=0;
    bool ready=segment && (!t.active() || t.until()+8>=job.segmentDeath);
    int cached=0;
    while(!rejected && !ready && t.active() && t.patchTrial(p.current)) {
        if(!job.timingProof(false)) return launchRoute(pl);
        // Account for the logical trial so cache hits do not change beam order.
        ++p.trials;
        t.advance();
        ready=segment && (!t.active() || t.until()+8>=job.segmentDeath);
        if(++cached>=64 && !ready && t.active()) {job.pending=Job::Pending::Timing;return;}
    }
    if(ready && !rejected) {
        p.current=std::move(t.base);
        t.base.clear();
        int at=job.segmentDeath;
        job.segmentDeath=0;
        p.failed(at,job.segmentAir);
        if(!p.check && job.segmentTransition>=0)
            for(auto& node:p.beam) if(node.death==at) node.transition=job.segmentTransition;
        return nextRoute(pl);
    }
    job.segmentDeath=0;
    p.current=std::move(t.base);
    t.base.clear();
    if(rejected || t.index<p.current.size()) {
        job.qualified=false;
        if(!rejected) {
            job.lostSecond=job.second;
            job.problem("Timing overlaps an adjacent input",p.current[t.index]);
        }
        job.repairTick=p.current[t.index];
        // If cadence fitting moved this takeoff, try the untouched press
        // timeline once before opening a subtree of local edits.
        if(!job.independent && t.index%2==0 && t.index<job.pressFallback.size() &&
           job.pressFallback[t.index]!=p.current[t.index]) {
            auto fallback=std::move(job.pressFallback);
            job.pressFallback.clear();
            std::erase(job.seeds,fallback);
            auto parent=p.current;
            if(p.accept(std::move(fallback))) {
                if(job.reachedFinish && !segment) {
                    std::swap(parent,p.current);
                    scheduleRepair(t.index,t.variant%2==0?1:-1);
                    std::swap(parent,p.current);
                } else p.push(parent,parent[t.index]+1,false,0);
                p.check=0;p.edit=-1;
                return launchRoute(pl);
            }
        }
        if(job.reachedFinish && !segment) {
            if(!rejected) {
                job.problemEdge=int(t.index);
                job.controlP2=job.second;
                job.problemShift=route::Tolerance::offsets[t.variant];
                job.phaseAtFailure="Timing";
            }
            if(job.lastLoggedRepair<0 || std::abs(job.repairTick-job.lastLoggedRepair)>12) {
                job.lastLoggedRepair=job.repairTick;
                geode::log::warn("Pathfinder local repair: {}",diagnosis());
            }
            scheduleRepair(t.index,t.variant%2==0?1:-1);
            return nextRoute(pl);
        }
        // Backtrack to the problem input, not the finish. Preserve the
        // remainder for nearby retimings before trying the other branches.
        p.push(p.current,p.current[t.index]+1,false,0);
        // Start on the side opposite the failing perturbation, leaving
        // room for both neighbours instead of walking one tick at a time.
        int direction=t.variant%2==0?1:-1;
        // A shifted press alone can shorten the hold below minEdge.
        // Try the whole hold too, retaining the rest of a completed route.
        auto press=t.index & ~std::size_t{1};
        if(press+1<p.current.size() && (job.reachedFinish || p.current[press+1]-p.current[press]<=route::minEdge+5)) {
            for(int d:{-5,5,-2,2}) {
                auto e=p.current;
                e[press]+=direction*d;
                e[press+1]+=direction*d;
                if(job.seeds.size()<42 && route::human(e) && !p.blocked(e))
                    job.seeds.push_back(std::move(e));
            }
        }
        for(int distance:{-6,6,-3,3,-2,-1,2,1}) {
            int delta=direction*distance;
            auto e=p.current;
            e[t.index]+=delta;
            if(route::human(e) && !p.blocked(e)) {
                if(job.seeds.size()>=48) {
                    // Retain the from-scratch fallback when repairs fill the queue.
                    auto first=job.seeds.begin();
                    job.seeds.erase(first+int(first->empty()));
                }
                job.seeds.push_back(std::move(e));
            }
        }
        return nextRoute(pl);
    }
    if(job.independent && !job.second && !job.partner.current.empty()) {
        job.select(true);
        t={};
        job.patched=-1; t.begin(p.current,job.extreme,job.obstacles);
        return checkTiming(pl);
    }
    job.select(false);
    job.verifyStart=Clock::now();
    bool reuse=job.qualified && job.proofP1==p.current &&
        (!job.independent || job.proofP2==job.partner.current);
    job.qualified=false;
    job.reusedProof=reuse;
    job.retries=0;
    job.verify=reuse?2:1;
    launchRoute(pl);
}

void saveRoute(PlayLayer* pl) {
    auto& s=state();
    Run run;
    run.inputs=s.queue;
    run.end=s.tick;
    run.completed=run.imported=true;
    auto fail=[&](char const* why){
        auto msg=fmt::format("Export at tick {} ({} inputs): {}",s.tick,s.queue.size(),why);
        geode::log::warn("Pathfinder: {}",msg);
        stopBusy(msg.c_str());
    };
    auto dir=saveDir()/"importar";
    std::error_code ec;
    std::filesystem::create_directories(dir,ec);
    if(ec) return fail("Could not create macro folder");
    auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto file=dir/fmt::format("Pathfinder-{}-{}.afw.json",pl->m_level->m_levelID.value(),stamp);
    auto original=file;
    for(unsigned n=1;std::filesystem::exists(file,ec) && !ec;++n) {
        file=original;
        file.replace_extension(std::to_string(n)+".afw.json");
    }
    if(ec) return fail("Cannot check macro destination. Nothing saved.");
    auto data=runJson(run).dump(matjson::NO_INDENTATION);
    auto tmp=file;
    tmp += ".tmp";
    if(!utils::file::writeString(utf(tmp),data).isOk()) {
        std::filesystem::remove(tmp,ec);
        return fail("Export failed. Nothing saved.");
    }
    // Check the actual file through the native macro reader. In particular
    // parseRun filters duplicate presses, which would silently alter a route.
    auto dataBack=utils::file::readJson(utf(tmp));
    auto saved=dataBack?parseRun(dataBack.unwrap()):Run{};
    if(!saved.completed || !saved.imported || saved.end!=run.end || saved.inputs.size()!=run.inputs.size() ||
       !std::equal(saved.inputs.begin(),saved.inputs.end(),run.inputs.begin(),[](Input const& x,Input const& y){
           return x.time==y.time && x.button==y.button && x.p1==y.p1 && x.down==y.down &&
               x.mode==y.mode && x.hold==y.hold && x.fly==y.fly && x.x==y.x && x.y==y.y &&
               x.sharedDual==y.sharedDual && x.x2==y.x2 && x.y2==y.y2;
       })) {
        std::filesystem::remove(tmp,ec);
        return fail("Macro readback failed. Nothing saved.");
    }
    std::filesystem::rename(tmp,file,ec);
    if(ec) {std::filesystem::remove(tmp,ec); return fail("Could not save macro");}
    geode::log::info("Pathfinder exported {} inputs at finish tick {}",run.inputs.size(),run.end);
    learningCommit(true);
    s.latestRoute=file;
    bool selected=selectVerifiedRoute(pl->m_level,run,data);
    stopBusy(selected?"Verified path saved in Macros and selected":"Saved in Macros. Select it manually to analyze.");
}
} // namespace

route::Live const& routeView() {return job.live;}
void clearRoute() {
    auto& port=job.portfolio;
    port.cancel();
    if(port.requests)geode::log::info("Pathfinder windows {} | GD trials beam {} A* {} Monte Carlo {} continuous {} contacts {} | conflicts {}",
        port.requests,port.uses[0],port.uses[1],port.uses[2],port.uses[3],port.uses[reach::ContactInput],port.blocked);
    if(job.trials)geode::log::info("Pathfinder stopped in {} | last processed tick {} | tries {} | simulated {} | last incident {}",
        job.phase(),job.previousTick,job.trials,job.simulated,
        job.phaseAtFailure.empty()?std::string("none"):diagnosis());
    job=Job{};
}

void startRouteSearch(PlayLayer* pl) {
    learningStart();
    clearRoute();
    job.start=job.lastGain=job.verifyStart=Clock::now();
    job.live.enabled=Mod::get()->getSettingValue<bool>("pathfinder-live");
    job.independent=pl->m_level->m_twoPlayerMode;
    job.extreme=Mod::get()->getSettingValue<bool>("pathfinder-extreme");
    job.planner.narrowGrid=job.partner.narrowGrid=job.extreme;
    job.checkpoints=Mod::get()->getSettingValue<bool>("checkpoints");
    auto& s=state();
    job.seeds.emplace_back();
    bool preferSelected=s.analyzed.inputs.empty() || (s.last.imported && !s.last.inputs.empty());
    auto const& source=preferSelected?s.last:s.analyzed;
    if(!source.inputs.empty() && source.inputs.size()<=20000) {
        if(job.independent) {
            auto second=seed(source,false,true);
            auto two=route::pressGuide(second);
            if(two.empty()) two=route::balancedGuide(second);
            job.partner.current=job.partner.guide=two;
            job.planner.otherTrack(two);
        }
        auto raw=seed(source,false);
        auto add=[&](Events e) {
            if(!e.empty() && e!=job.seeds.back()) job.seeds.push_back(std::move(e));
        };
        // A loaded analysis and a later recording can differ. Try both
        // without ever splicing a P1 seed onto an unrelated P2 guide.
        auto const& alternative=preferSelected?s.analyzed:s.last;
        if(!job.independent && !alternative.inputs.empty() && alternative.inputs.size()<=20000)
            add(route::balancedGuide(seed(alternative,false)));
        // Imported macros can use either frame origin. Probe the complete
        // timeline without rounding individual spacings or mixing P1/P2.
        auto balanced=route::balancedGuide(raw);
        auto preserved=route::pressGuide(raw);
        if(!job.independent && !balanced.empty()) {
            for(int d:{1,-1}) {
                auto shifted=preserved.empty()?balanced:preserved;
                for(auto& edge:shifted) edge+=d;
                if(route::human(shifted)) add(std::move(shifted));
            }
        }
        add(route::fitGuide(raw));
        add(std::move(balanced));
        job.planner.guide=job.seeds.back();
        if(!preferSelected) add(route::balancedGuide(seed(source,true)));
        if(!job.independent) {
            rankGuides(job.seeds);
        }
        // An exact valid import takes priority. With short taps try the
        // minimax fit first, then a candidate preserving all takeoffs.
        if(!preserved.empty()) {
            if(preserved==raw) {
                std::erase(job.seeds,raw);
                job.planner.guide=raw;
                job.seeds.push_back(raw);
            } else if(!job.independent && preserved!=job.planner.guide) {
                job.pressFallback=preserved;
                std::erase(job.seeds,preserved);
                job.seeds.insert(job.seeds.end()-1,std::move(preserved));
            }
        }
    }
    geode::log::info("Pathfinder start | extreme {} | live {} | independent {} | checkpoints {} | source events {} | guide candidates {}",
        job.extreme,job.live.enabled,job.independent,job.checkpoints,source.inputs.size(),job.seeds.size()-1);
    nextRoute(pl);
}


void routeCollision(bool second,int objectID) {
    job.lostSecond=second;job.collisionID=objectID;
    if(!job.live.enabled) return;
    auto pl=PlayLayer::get();
    if(!pl) return;
    auto p=second?pl->m_player2:pl->m_player1;
    if(p) job.live.collision(second,objectID,state().tick,p->getPositionX(),p->getPositionY());
}

void sampleFlight(PlayLayer* pl,int tick) {
    // Only the last 208 ticks can be queried at a new frontier. Keep
    // one extra position for velocity. Record the final replay in full.
    if(!state().dead && (job.verify==2 || (learningAvailable() && !job.verify &&
       !job.tolerance.active() && !job.planner.check &&
       (job.independent || tick>=job.planner.furthest-209))))
        learningTick(pl,tick,!job.verify);
    auto a=pl->m_player1;
    if(!a || job.flat) return;
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    if(!job.verify && !job.reachedFinish && !job.tolerance.active() && !state().dead &&
       !state().completed && !job.planner.check && !job.repairing) {
        auto record=[&](auto p,int lane){
            auto m=motion(p);
            int mode=p->m_isShip?1:p->m_isBall?2:p->m_isBird?3:p->m_isDart?4:p->m_isRobot?5:p->m_isSpider?6:p->m_isSwing?7:0;
            float half=std::clamp(float(m.size>0?15*m.size:15.),3.f,45.f);
            if(!std::isfinite(half) || p->m_wasTeleported || dashing(p))return;
            job.portfolio.record(lane,{tick,mode,m.x,m.y,0,0,half,bool(p->m_isOnGround),bool(p->m_isUpsideDown),dual,m.gravity});
        };
        record(a,0);
        if(dual)record(pl->m_player2,1);
        if(tick==4 && job.trials==1 && job.planner.current.empty())predict(pl,157,0,true);
    }
    if(job.live.enabled && !state().dead) {
        auto point=[&](auto player,int lane){
            job.live.current[lane].add(player->getPositionX(),player->getPositionY(),tick,player->m_wasTeleported);
        };
        point(a,0);
        if(dual) point(pl->m_player2,1);
        else job.live.current[1].count=0;
    }
    // Remember actionable takeoff ticks, even when a long fall ends far
    // outside the collision-centred sweep.
    if(!state().dead && !job.verify) {
        auto ground=[&](auto player,int lane) {
            if(player->m_isOnGround && !player->m_isShip && !player->m_isDart &&
               !player->m_isSwing && stable(player)) job.ground[lane]=tick+1;
        };
        ground(a,0);
        if(dual) ground(pl->m_player2,1);
    }
    // Called immediately before each physics command and once at the end.
    // Grouping commands into different render updates must not invalidate a route.
    if((job.verify || job.qualifying) && !job.diverged) {
        RouteFrame frame{tick,dual,motion(a),dual?motion(pl->m_player2):Motion{}};
        if(job.verify==1 && std::size_t(tick)!=job.trace.size()) {
            job.mismatch=fmt::format("Expected tick {}, got {}",job.trace.size(),tick);
            job.diverged=true;
            job.mismatchTick=tick;
        } else if(job.qualifying || job.verify==1) job.trace.push_back(frame);
        else if(job.compared>=job.trace.size() || job.trace[job.compared]!=frame) {
            job.diverged=true;
            job.mismatchTick=tick;
            if(job.compared>=job.trace.size()) job.mismatch="Extra physics command";
            else {
                auto const& expected=job.trace[job.compared];
                job.lostSecond=dual && expected.dual && expected.a==frame.a && expected.b!=frame.b;
                auto const& x=job.lostSecond?expected.b:expected.a;
                auto const& y=job.lostSecond?frame.b:frame.a;
                job.mismatch=fmt::format("expected/actual tick {}/{}, dual {}/{}, x {}/{}, y {}/{}, vy {}/{}, flags {}/{}, gravity {}/{}, scale {}/{}, speed {}/{}",
                    expected.tick,tick,expected.dual,dual,x.x,y.x,x.y,y.y,x.vy,y.vy,x.flags,y.flags,x.gravity,y.gravity,x.size,y.size,x.speed,y.speed);
            }
        } else ++job.compared;
    }
    if(a->m_wasTeleported || dashing(a) ||
       (dual && (pl->m_player2->m_wasTeleported || dashing(pl->m_player2))))
        job.transition=tick;
    job.flat |= job.flight[0].flat(tick,a->getPositionY(),a->m_isShip && !a->m_isOnGround && !dashing(a) && !a->m_wasTeleported);
    if(dual) {
        auto b=pl->m_player2;
        if(job.flight[1].flat(tick,b->getPositionY(),b->m_isShip && !b->m_isOnGround && !dashing(b) && !b->m_wasTeleported))
            job.flat=job.lostSecond=true;
    } else if(job.flight[1].count) job.flight[1].flat(tick,0.f,false);
    if(job.flat) job.flatTick=tick;
}

// Freeze the terminal sample at the native finish callback. Additional
// commands in this render update can still move the actual player.
void captureRouteFinish(PlayLayer* pl) {
    if(job.finishCaptured || state().dead) return;
    job.finishCaptured=true;
    sampleFlight(pl,state().tick);
}

bool routeWaitingForField() {
    return job.awaitingField && job.portfolio.work && job.portfolio.work->done<2;
}
bool continueRouteSearch() {
    if(job.stagnant()>=(job.extreme?300.:90.)) {
        geode::log::warn("Pathfinder stalled in {} at tick {}, lane {}, edge {}",job.phase(),state().tick,job.second?2:1,job.tolerance.index);
        if(job.tolerance.active() || job.verify || !job.lastProblem) {
            job.lostSecond=job.second;
            job.problem("No improvement in position, timing or verification",state().tick);
        }
        routeFailed(job.extreme?"Stalled for 300s":"Stalled for 90s");
        return true;
    }
    if(routeWaitingForField())return true;
    auto task=job.pending;
    if(task==Job::Pending::None) return false;
    job.pending=Job::Pending::None;
    auto pl=PlayLayer::get();
    if(!pl) stopBusy("Level closed. Nothing saved.");
    else if(task==Job::Pending::Timing) checkTiming(pl);
    else nextRoute(pl,task==Job::Pending::Other);
    return true;
}

void stepRoute() {
    auto pl=PlayLayer::get();
    if(!pl) return stopBusy("Level closed. Nothing saved.");
    auto& s=state();
    auto& p=job.planner;
    auto a=pl->m_player1;
    if(!a || (pl->m_gameState.m_isDualMode && !pl->m_player2))
        return stopBusy("Missing player during simulation. Nothing saved.");
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    // A paused or broken checkpoint may return from update indefinitely
    // without a single physics command. Retry the same queue from spawn.
    if(!s.completed && !s.dead && s.tick<=job.previousTick) {
        if(++job.idle<256) return;
        if(job.recoveries++) {
            job.problem("No physics commands after reset",s.tick);
            return routeFailed("Physics stopped. Resume the level and retry");
        }
        job.anchors.clear();
        job.timings={}; job.tolerance.passed=0; job.checkpoints=false;
        job.fromStart=true;
        return launchRoute(pl);
    }
    job.idle=0;
    // Reaching the same frozen tick after a restart is not recovery.
    if(s.tick>job.maxTick) job.recoveries=0;
    job.simulated+=std::max(0,s.tick-job.previousTick);
    job.previousTick=s.tick;
    if(!s.completed && !s.dead && (a->m_isDead || (dual && pl->m_player2->m_isDead))) {
        routeCollision(!a->m_isDead,0);
        s.dead=true;
        s.deathTick=s.tick;
    }
    if(s.completed) captureRouteFinish(pl);
    else if(!job.verify && !job.qualifying) sampleFlight(pl,s.tick);
    if(job.qualifying && s.tick>job.maxTick && s.tick/240>job.maxTick/240) job.gained();
    if(job.verify && s.tick>job.verifiedThrough[job.verify-1]) {
        job.verifiedThrough[job.verify-1]=s.tick;
        job.gained();
    } else if(job.tolerance.active()) {
        auto progress=4*job.tolerance.index+job.tolerance.variant;
        auto& best=job.timingBest[job.second];
        if(progress>best) {best=progress;job.failures=0;job.gained();}
    }
    job.maxTick=std::max(job.maxTick,s.tick);
    // A zero-speed portal or loop can keep producing physics ticks forever.
    if(!s.completed && !s.dead && s.tick-job.lastMotion>=240) {
        float at=pl->getCurrentPercent();
        if(std::isfinite(at) && at>job.localBest+.001f) {
            job.localBest=at;job.lastMotion=s.tick;
        } else if(s.tick-job.lastMotion>=14400 && s.next>=s.queue.size()) {
            job.problem("60 simulated seconds without forward progress or pending inputs",s.tick);
            // A guide can enter a loop even though the unguided opening is
            // viable. Never treat this timeout as a proven collision prefix.
            if(job.independent && !job.verify && !job.tolerance.active() && !job.blankDualTried &&
               (!p.current.empty() || !job.partner.current.empty())) {
                job.blankDualTried=true;
                job.select(false);
                job.qualifying=job.qualified=job.repairing=false;
                job.anchors.clear();
                job.timings={};job.tolerance={};
                job.repairs.clear();
                job.planner={};job.partner={};
                job.planner.narrowGrid=job.partner.narrowGrid=job.extreme;
                job.otherSeeds.clear();job.seeds.clear();
                job.pairBest={};job.pairTick=job.jointCursor=job.repetitions=0;
                job.pairedAttempt=false;job.suggestion.clear();
                job.fromStart=true;
                job.seeds.emplace_back();
                return nextRoute(pl);
            }
            if(job.qualifying && !job.verify && !job.independent && !job.seeds.empty()) {
                job.qualifying=job.qualified=false;
                job.anchors.clear();
                job.fromStart=true;
                job.planner.guide.clear();
                job.seeds.clear();
                job.seeds.emplace_back();
                return nextRoute(pl);
            }
            return routeFailed("Stalled");
        }
    }
    if(!job.tolerance.active() && !job.verify && (s.tick>=job.maxTick || s.tick%24==0 || s.completed || s.dead)) {
        float fraction=std::clamp(pl->getCurrentPercent()/100.f,0.f,.9999f);
        if(fraction>job.best) {
            if(fraction>=job.lastGainFraction+.0001f) {
                job.lastGainFraction=fraction;
                job.gained();
            }
            job.best=fraction;
        }
    }
    // Count new records from separate attempts, not successive ticks of one run.
    if(!job.tolerance.active() && !job.verify && !p.check && (s.dead || job.flat))
        job.trend.observe(job.elapsed(),job.best);
    if(!job.tolerance.active() && !job.verify && !p.check && s.tick>job.frontier+8) {
        if(job.best>=.97f && s.tick-job.lastMotion<14400) job.gained();
        job.frontier=s.tick;job.failures=0;
    }
    auto& t=job.tolerance;
    // An update can cover multiple commands. Cache and decide the same
    // inclusive horizon, independent of the render batch size. Never
    // shorten the nominal run or either verification replay.
    bool collision=s.dead && (!t.active() || s.deathTick<=t.until());
    bool flat=job.flat && (!t.active() || job.flatTick<=t.until());
    bool failed=collision || flat || job.diverged ||
        (job.verify==2 && s.completed && job.compared!=job.trace.size());
    if(job.verify && s.completed && !job.diverged && (s.next!=s.queue.size() ||
        (job.verify==2 && (s.tick!=job.finishTick || job.compared!=job.trace.size())))) {
        job.mismatch=fmt::format("End tick {} vs {}, inputs {}/{}, trace {}/{}",
            s.tick,job.finishTick,s.next,s.queue.size(),job.compared,job.trace.size());
        failed=true;
    }
    if(failed && !p.check) {
        job.problem(flat?"Straight flight exceeded the realism limit":
            !s.dead?"Verification replay diverged":t.active()?"Timing offset caused a collision":
            "Collision on the attempted route",s.dead?s.deathTick:job.diverged?job.mismatchTick:s.tick);
    }
    if(failed && job.verify && (job.retries==0 || job.retries==(job.extreme?2:1)))
        geode::log::warn("Pathfinder: {}",diagnosis());
    if(failed && !job.verify && !t.active() && !job.repairing && job.failures>=(job.extreme?16384:4096))
        return routeFailed("Search stopped after repeated failures");
    if(t.active()) {
        // Completion may happen before the shifted edge in the same update.
        bool missed=false;
        if(s.completed || s.tick>=t.until()) {
            int when=p.current[t.index];
            auto end=s.queue.begin()+std::min(s.next,s.queue.size());
            auto it=std::lower_bound(s.queue.begin(),end,when,
                [](Input const& e,int tick){return e.time<tick;});
            while(it!=end && it->time==when && it->p1==job.second) ++it;
            missed=it==end || it->time!=when || it->down!=(t.index%2==0);
        }
        if((failed || missed) && job.anchorTick) {
            // One failed perturbation does not invalidate all other branches.
            // Confirm it from zero before eliminating a timing.
            job.fromStart=true;
            return launchRoute(pl);
        }
        if(missed && !failed) {
            job.lostSecond=job.second;
            job.problem("Shifted input was not delivered before the test ended",p.current[t.index]);
        }
        if(failed || missed) {
            if(collision && !job.independent && !job.anchorTick)
                p.rejectTiming(p.current,t.index,s.deathTick,t.narrow?1:2);
            return checkTiming(pl,true);
        }
        if(s.completed || s.tick>=t.until()) {
            if(!s.completed) job.timingProof(true);
            t.advance();
            return checkTiming(pl);
        }
    }
    if(failed && job.repairing && !job.verify && !t.active() && !job.qualifying) {
        // A stale snapshot must not consume an otherwise legal repair.
        if(job.anchorTick){job.fromStart=true;return launchRoute(pl);}
        return nextRoute(pl);
    }
    if(!failed && !s.completed && !job.verify && !job.qualifying && p.check && p.finishProbe(s.tick)) {
        return nextRoute(pl);
    }
    if(!failed && !s.completed) {
        // Reuse the last released state before the earliest shifted press
        // across all four timing checks. Never snapshot a shifted input.
        bool nearPress=t.active() && t.variant==(t.narrow?2:0) && t.index%2==0 &&
            s.tick>=t.base[t.index]-(t.narrow?5:6) && s.tick>=job.lastAnchor+4;
        // Cache the released approach to the next input as well as
        // regular checkpoints. A late improvement may require hundreds
        // of attempts after the same long hold.
        bool beforeInput=!t.active() && (job.qualifying || s.tick+8<job.obstacle) && s.next<s.queue.size() && s.queue[s.next].time-s.tick<=7 &&
            s.queue[s.next].time-s.tick>=4 && s.tick>=job.lastAnchor+16;
        bool explore=!job.verify && !t.active() && !p.check;
        if((!explore || s.tick>job.obstacle || s.tick+8<job.obstacle) &&
           (!t.active() || s.tick<t.base[t.index]-(t.narrow?1:2)) &&
           !job.verify && (!job.qualifying || job.trials==1) && !p.check && job.checkpoints && stable(a) &&
           (!dual || stable(pl->m_player2)) && s.next%2==0 &&
           (nearPress || beforeInput || s.tick>=job.lastAnchor+
            (p.trials>1 && !t.active() && s.tick>=p.parentTick-192?24:96)) &&
           (!job.independent || std::count_if(s.queue.begin(),s.queue.begin()+s.next,[](auto const& e){return e.p1;})%2==0) &&
           pl->m_player2) {
            // Do not recreate an unchanged checkpoint on each repeated prefix.
            auto atTick=std::lower_bound(job.anchors.begin(),job.anchors.end(),s.tick,
                [](Anchor const& x,int tick){return x.tick<tick;});
            for(;atTick!=job.anchors.end() && atTick->tick==s.tick;++atTick)
                if(atTick->matches(s.queue)) {job.lastAnchor=s.tick;return;}
            Anchor snap;
            snap.checkpoint=pl->createCheckpoint();
            if(snap.checkpoint) {
                snap.tick=s.tick;
                snap.flight=job.flight;
                snap.ground=job.ground;
                snap.dual=dual;
                snap.prefix.reserve(s.next);
                for(std::size_t i=0;i<s.next;++i)
                    snap.prefix.push_back(2*int(s.queue[i].time)+int(!s.queue[i].p1));
                snap.pose[0]=motion(a);
                if(dual)snap.pose[1]=motion(pl->m_player2);
                snap.player[0]=tc::PlayerState::of(a);
                snap.player[1]=tc::PlayerState::of(pl->m_player2);
                job.lastAnchor=s.tick;
                auto& anchors=job.anchors;
                auto at=std::upper_bound(anchors.begin(),anchors.end(),snap.tick,
                    [](int tick,Anchor const& a){return tick<a.tick;});
                auto index=at-anchors.begin();
                if(index>=3 && anchors[index-3].tick==snap.tick) {
                    anchors.erase(anchors.begin()+index-3);
                    at=anchors.begin()+index-1;
                }
                anchors.insert(at,std::move(snap));
                if(anchors.size()>48) {
                    // Keep the shared approach during local exploration.
                    // Do not evict a useful older prefix for every failed tail.
                    // Earlier attempts evicted the common entrance when
                    // a later checkpoint from another branch was present.
                    // Reserve a sparse set of exact return points behind the
                    // furthest collision. Prefer evicting speculative tails.
                    auto drop=anchors.end();
                    if(!job.independent && p.jointAt && !t.active()) {
                        int last=-100000;
                        for(auto i=anchors.begin();i!=anchors.end();++i) {
                            bool recent=i->tick>=p.jointAt-960 && i->tick<p.jointAt;
                            if(recent && i->tick>=last+36 && i->onApproach(p.entrance)) {
                                last=i->tick;
                                continue;
                            }
                            if(i->tick==job.lastAnchor) continue;
                            if(drop==anchors.end()) drop=i;
                            if(!i->matches(s.queue)) {drop=i;break;}
                        }
                    } else drop=std::find_if(anchors.begin(),anchors.end(),[&](auto const& x){
                        return x.tick<=s.tick && !x.matches(s.queue);
                    });
                    if(drop==anchors.end()) {
                        if(t.active() && anchors.back().tick>job.lastAnchor) drop=anchors.end()-1;
                        else drop=anchors.begin()+(anchors.front().tick==job.lastAnchor);
                    }
                    anchors.erase(drop);
                }
            }
        }
        return;
    }
    // A checkpoint can reach a spurious finish. Confirm the nominal route
    // before spending hundreds of timing trials or claiming it is automatic.
    // A nearby replacement for a failed edge can be screened before
    // another long run from spawn. Only defer if an earlier full finish
    // exists and every edge was delivered. Verification still requires
    // TWO fresh complete traces for this changed sequence.
    bool screenRepair=s.completed && job.anchorTick && job.reachedFinish && job.repairTick && !job.independent &&
        s.next && s.next==s.queue.size() && t.previous.size()==p.current.size() &&
        std::equal(p.current.begin(),p.current.end(),t.previous.begin(),
            [](int x,int y){return std::abs(x-y)<=8;});
    if(!failed && s.completed && job.anchorTick && !job.verify && !screenRepair) {
        job.fromStart=true;
        job.qualifying=true;
        job.verifyStart=Clock::now();
        return launchRoute(pl);
    }
    if(job.qualifying) {
        job.qualifying=false;
        job.qualified=!failed && s.completed && !job.anchorTick && s.next==s.queue.size() &&
            job.trace.size()==std::size_t(s.tick)+1 && !job.trace.empty() &&
            std::all_of(job.trace.begin(),job.trace.end(),[&](RouteFrame const& f){
                return f.tick==&f-job.trace.data();
            }) &&
            job.trace.front().tick==0 && job.trace.back().tick==s.tick;
        if(job.qualified)job.finishTick=s.tick;
        if(failed && job.repairing) return nextRoute(pl);
        // A complete guide with a local collision can contain thousands
        // of useful later commands. Retain both lanes and try the nearest
        // press and release before a new search truncates the suffix.
        if(failed && job.pressFallback.empty() && job.trials==1 && s.dead && !job.verify &&
            p.current.size()>=4 && job.problemEdge>=0 && !job.independent &&
            std::size_t(job.problemEdge+1)<p.current.size() && s.deathTick-p.current[job.problemEdge]<=144) {
            p.push(p.current,s.deathTick,false,0);
            scheduleRepair(std::size_t(job.problemEdge),1);
            auto& edits=job.repairs.back().edits;
            if(job.problemEdge%2) {
                for(int d:{-2,2,-1,1}) edits.push_back({std::size_t(job.problemEdge-1),1,d});
            }
            return nextRoute(pl);
        }
    }
    if(!failed && s.completed) {
        job.trialAt=0;job.origin.clear();
        if(job.proposed) {
            ++job.portfolio.wins[job.portfolio.arm];
            job.proposed=false;
        }
    }
    // A thrown-away verification is never counted as a successful run.
    // Keep the exact candidate and restart BOTH traces from spawn before
    // pruning on a transient reset, collision, trace or finish mismatch.
    if(job.verify && failed && job.retries<(job.extreme?2:1)) {
        ++job.retries;
        job.qualified=job.reusedProof=false;
        job.verify=1;
        job.verifyStart=Clock::now();
        // Retrying the same pair must not reset the stall clock. Only a
        // later failing edge or a new verified frontier counts as progress.
        job.fromStart=true;
        return launchRoute(pl);
    }
    if(!failed && s.completed && !s.next)
        return stopBusy("Level completed without inputs. No macro needed.");
    if(!failed && s.completed && s.next>0) {
        if(!job.verify) {
            job.repairing=false;
            if(screenRepair) job.qualified=false;
            if(!job.everFinished) job.gained();
            job.everFinished=true;
            job.reachedFinish=true;
            job.pairedAttempt=false;
            job.select(false);
            if(job.independent) {
                auto count=std::size_t(std::count_if(s.queue.begin(),s.queue.begin()+s.next,[](auto const& e){return e.p1;}));
                p.current.resize(count);
                job.partner.current.resize(s.next-count);
                job.partner.check=0;
                t={};
            } else p.current.resize(s.next);
            if(job.qualified) {
                job.proofP1=p.current;
                if(job.independent)job.proofP2=job.partner.current;
            }
            p.check=0;
            job.patched=-1; t.begin(p.current,job.extreme,job.obstacles);
            job.timingStart=Clock::now();
            job.timingSkipped=t.index;
            return checkTiming(pl);
        }
        if(s.next==s.queue.size() && job.verify==1) {
            job.finishTick=s.tick;
            job.verify=2;
            return launchRoute(pl);
        }
        if(s.next==s.queue.size() && job.verify==2 && s.tick==job.finishTick)
            return saveRoute(pl);
        job.problem("Inconsistent finish or undelivered inputs",s.tick);
        return routeFailed("Verification state error");
    }
    if(job.verify) {
        job.verify=0;
        job.timings={}; job.tolerance.passed=0;
        job.anchors.clear();
        p.edit=-1;
        job.tolerance.previous.clear();
        job.checkpoints=false;
        if(job.reachedFinish && job.problemEdge>=0) {
            job.select(job.controlP2);
            scheduleRepair(std::size_t(job.problemEdge),1);
            return nextRoute(pl);
        }
    }
    int at=s.dead?s.deathTick:s.tick;
    if(job.anchorTick && (at<=job.anchorTick+8 || (job.failures>0 && job.failures%128==0))) {
        std::erase_if(job.anchors,[&](Anchor const& snap){
            return snap.tick==job.anchorTick && snap.matches(s.queue);
        });
        // The immediate snapshot is suspect. Use an older matching
        // checkpoint if possible. Timing failures still confirm from spawn.
        if(job.failures>0 && job.failures%128==0) job.fromStart=true;
        return launchRoute(pl);
    }
    if(job.proposed) {
        if(at>job.portfolio.at)++job.portfolio.wins[job.portfolio.arm];
        job.proposed=false;
    }
    if(s.dead && !p.check && !job.reachedFinish && !job.trialAt){
        if(!job.anchorTick && job.portfolio.work)
            job.portfolio.learn(p.current,job.partner.current,job.second,at);
        predict(pl,at,job.lostSecond?1:0);
    }
    if(s.dead && !p.check && at>job.obstacle && at>0) job.obstacles.insert(at);
    job.obstacle=std::max(at,job.obstacle);
    if(!job.independent && !job.anchorTick && s.dead && !p.check && !t.active() && at>0)
        p.rejectPrefix(p.current,at);
    if(job.trialAt) {
        bool advanced=at>job.trialAt;
        job.trialAt=0;
        if(!advanced) {
            p.current.swap(job.origin);
            job.origin.clear();
            // Preserve the planner schedule. job.trials counts actual work.
            --p.trials;
            return nextRoute(pl);
        }
        job.origin.clear();
    }
    if(job.independent && !p.check) {
        if(job.pairedAttempt && at<=job.pairTick) {
            p.current=job.pairBest[job.second];
            job.partner.current=job.pairBest[!job.second];
            p.otherTrack(job.partner.current);
            p.edit=-1;
            at=job.pairTick;
        }
        job.pairedAttempt=false;
        job.rememberPair(at);
        bool channel=job.channel(job.lostSecond,at);
        if(job.repetitions>=12 && at==job.pairTick && job.repetitions%2==0 &&
           job.pairedInput()) return launchRoute(pl);
        if(job.second!=channel) {
            job.select(channel);
            p.edit=-1;
            // Never strand the next search with a partner known to die
            // before this obstacle. The restored pair is a seed, not proof.
            if(at<job.pairTick || job.repetitions>=8) {
                job.partner.current=job.pairBest[!channel];
                p.current=job.pairBest[channel];
                p.otherTrack(job.partner.current);
                at=job.pairTick;
            }
            if(at>32 && job.seeds.size()<48) {
                auto until=std::upper_bound(p.current.begin(),p.current.end(),at-30-route::minEdge);
                Events e(p.current.begin(),until);
                if(e.size()%2) e.pop_back();
                e.push_back(at-30);
                e.push_back(at-12);
                job.seeds.push_back(std::move(e));
            }
        }
    }
    if(!p.check && at>=p.furthest && job.seeds.size()<=1 && !job.pairedAttempt) {
        auto dnaSeed=learnedSeed(p.current,at,job.second);
        if(!dnaSeed.empty() && !p.blocked(dnaSeed)) {
            if(job.independent)job.seeds.push_back(std::move(dnaSeed));
            else {job.suggestion=std::move(dnaSeed);job.suggestedAt=at;}
        }
    }
    auto flight=[](auto player){return player->m_isShip || player->m_isDart || player->m_isSwing;};
    bool air=flight(a) || (dual && flight(pl->m_player2));
    int lane=(job.independent?job.second:job.lostSecond)?1:0;
    int edge=job.ground[lane];
    if(!p.check && !air && edge>2 && at-edge>48 && edge!=job.triedGround[lane]) {
        job.triedGround[lane]=edge;
        // Keep all earlier commands intact. Prefer a takeoff a few ticks
        // before the ledge, then try earlier positions and longer holds.
        for(int lead:{42,24,13,7,3}) {
            int press=edge-lead;
            if(press<3 || job.seeds.size()>=48) continue;
            auto last=std::upper_bound(p.current.begin(),p.current.end(),press-route::minEdge);
            Events e(p.current.begin(),last);
            if(e.size()%2) e.pop_back();
            e.push_back(press);
            e.push_back(press+(lead==13?44:18+lead%9));
            if(route::human(e) && !p.blocked(e)) job.seeds.push_back(std::move(e));
        }
    }
    if(p.check) p.probeFailure(at,air);
    else {
        auto affected=job.independent && job.second ? pl->m_player2 : a;
        bool variable=(affected && affected->m_isRobot) ||
            (!job.independent && dual && pl->m_player2->m_isRobot);
        // Inspect only settled inputs behind the current obstacle. Leave
        // space for a 144-tick probe and the last simulation update.
        if(!job.independent && job.checkpoints && at>=job.segmentThrough+480 &&
           !p.current.empty() && p.current.front()+152<at) {
            job.segmentThrough=at;
            job.segmentDeath=at;
            job.segmentAir=air;
            job.segmentTransition=job.transition>=0 && at-job.transition<=240 ? job.transition : (variable?at:-1);
            job.patched=-1; t.begin(p.current,job.extreme,job.obstacles);
            job.timingStart=Clock::now();
            job.timingSkipped=t.index;
            return checkTiming(pl);
        }
        p.failed(at,air);
        if(!p.check && (variable || (job.transition>=0 && at-job.transition<=240)))
            for(auto& node:p.beam) if(node.death==at) node.transition=job.transition>=0?job.transition:at;
    }
    nextRoute(pl);
}

float routeProgress() {
    if(job.segmentDeath) return .9f*job.best;
    if(job.tolerance.active()) return .9f+.05f*(float(job.timingDone())+float(job.tolerance.fraction()))/job.timingTotal();
    if(job.verify) return .95f+.025f*(job.verify-1+std::min(1.f,float(state().tick)/std::max(1,job.finishTick>0?job.finishTick:job.maxTick)));
    return job.reachedFinish?.9f:.9f*job.best;
}
std::string routeStatus() {
    auto elapsed=job.elapsed();
    auto eta=[](double left) {
        if(!std::isfinite(left) || left<=0) return std::string("ETA calculating");
        auto seconds=std::max(1LL,static_cast<long long>(std::ceil(left)));
        return fmt::format("ETA {}m {:02d}s",seconds/60,seconds%60);
    };
    auto spent=static_cast<long long>(elapsed);
    auto clock=fmt::format("{}:{:02d}",spent/60,spent%60);
    auto& t=job.tolerance;
    if(routeWaitingForField())return fmt::format("Predicting routes   {}\nETA calculating   -   F6 cancels",clock);
    if((t.active() || job.verify) && job.stagnant()>=12. && job.idle)
        return fmt::format("{} - ETA stalled at tick {}   {}\nTry {}   -   F6 cancels",
            job.verify?"Verification":"Timing",state().tick,clock,job.trials);
    if(t.active()) {
        auto count=job.timingDone();
        auto total=job.timingTotal();
        if(job.segmentDeath) {
            auto end=std::lower_bound(t.ends.begin(),t.ends.end(),job.segmentDeath-8);
            total=std::size_t(end-t.ends.begin());
        }
        double done=double(count)+t.fraction();
        auto seconds=std::chrono::duration<double>(Clock::now()-job.timingStart).count();
        double measured=done-job.timingSkipped;
        double left=measured>=2. && seconds>=2. ? seconds*(total-done)/measured : 0.;
        std::string phase=eta(left);
        return fmt::format("{}{}  {} / {}   {}\n{}   -   F6 cancels",
            job.segmentDeath?"Section timing":"Finish found / timing",job.independent?(job.second?" P2":" P1"):"",
            count+1,total,clock,phase);
    }
    if(job.verify) {
        double done=job.verify-1+std::min(1.,double(state().tick)/std::max(1,job.finishTick>0?job.finishTick:job.maxTick));
        auto seconds=std::chrono::duration<double>(Clock::now()-job.verifyStart).count();
        double measured=done-(job.reusedProof?1.:0.);
        return fmt::format("{} {} / 2   {}\n{}   -   F6 cancels",job.retries?"Rechecking":"Verifying",job.verify,clock,
            measured>0 && seconds>=.1?eta(seconds*(2.-done)/measured):"ETA calculating");
    }
    if(job.repairing && !job.qualifying)
        return fmt::format("Local repair at tick {}   {}\nTry {}   ETA {}   -   F6 cancels",job.repairTick,clock,job.trials,
            job.stagnant()>=12.?"stalled":"unknown");
    if(job.qualifying) {
        auto target=std::max(job.finishTick,job.maxTick);
        auto progressTick=state().tick;
        double span=std::chrono::duration<double>(Clock::now()-job.verifyStart).count();
        auto value=job.trials>1 && target>progressTick && progressTick>0 && span>.1 ?
            eta(span*(target-progressTick)/progressTick):std::string("ETA calculating");
        return fmt::format("Checking route   {}\n{}   -   F6 cancels",clock,value);
    }
    if(job.planner.rescanning) return fmt::format(
        "Retrying approach at tick {}   {}\nTry {}   -   ETA unknown   -   F6 cancels",
        job.planner.rescueAt,clock,job.trials);
    double remaining=job.trend.estimate(elapsed);
    if(job.best>job.trend.best+.0001 || job.best>=.99f) remaining=0.;
    if(job.best>=.99f && !job.reachedFinish && job.stagnant()<12.)
        return fmt::format("Reach {:.2f}%   Waiting for finish\n{}   ETA unknown   -   F6 cancels",job.best*100.,clock);
    if(job.reachedFinish && job.stagnant()<12.)
        return fmt::format("Searching alternatives   {}\nTry {}   ETA unknown   -   F6 cancels",clock,job.trials);
    auto label=job.recovering ? std::string("ETA stalled - retrying from start") : job.stagnant()>=12. ?
        fmt::format("ETA stalled - tick {} ({})",job.lastProblem?job.lastProblem:job.maxTick,
            job.problemP2?"P2":"P1") : remaining>=5. && elapsed-job.trend.last<4. && job.trials>=3 ? "Search "+eta(remaining) : std::string("ETA calculating");
    return fmt::format("Reach {:.2f}%   Try {}   {}\n{}   -   F6 cancels",
        job.best*100.,job.trials,clock,label);
}
} // namespace afw
