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
    bool operator==(Motion const&) const = default;
};
template<class P> Motion motion(P* p) {
    int flags=p->m_isShip | (p->m_isDart<<1) | (p->m_isSwing<<2) |
        (p->m_isRobot<<3) | (p->m_isSpider<<4) | (p->m_isBall<<5) |
        (p->m_isBird<<6) | (p->m_isUpsideDown<<7) | (dashing(p)<<8) |
        (p->m_isOnSlope<<9) | (p->m_isOnGround<<10);
    return {p->getPositionX(),p->getPositionY(),double(p->m_yVelocity),flags};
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
    int tick=0;
    Events prefix;
    std::array<route::Flight,2> flight;
    bool dual=false;
    bool matches(std::vector<Input> const& queue) const {
        if(prefix.size()>queue.size() || (prefix.size()<queue.size() && queue[prefix.size()].time<=tick)) return false;
        for(std::size_t i=0;i<prefix.size();++i)
            if(prefix[i]!=2*int(queue[i].time)+int(!queue[i].p1)) return false;
        return true;
    }
};
struct Job {
    route::Planner planner, partner;
    bool independent=false, second=false, lostSecond=false;
    int transition=-1;
    int segmentDeath=0,segmentThrough=0,segmentTransition=-1;
    bool segmentAir=false;
    int lastCollision=0, repetitions=0;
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
    void select(bool p2) {
        if(!independent || second==p2) return;
        std::swap(planner,partner);
        seeds.swap(otherSeeds);
        second=p2;
    }
    route::Tolerance tolerance;
    std::array<route::Flight,2> flight;
    std::vector<Events> seeds;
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
    int lastAnchor=0;
    int verify=0, finishTick=0, anchorTick=0, maxTick=0;
    bool flat=false, checkpoints=false, fromStart=false;
    float best=0;
} job;

Events seed(Run const& run,bool center,bool second=false) {
    Events out;
    auto const& results=state().results;
    for(auto const& input:run.inputs) {
        if(input.p1==second) continue;
        if(input.button!=1 || !std::isfinite(input.time) ||
           input.time<0 || input.time>1.e8 || input.down!=(out.size()%2==0)) return {};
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
        if(!out.empty()) at=std::max(at,out.back()+route::minEdge);
        if(input.down && out.size()>=2) at=std::max(at,out[out.size()-2]+route::minPress);
        out.push_back(at);
    }
    return out;
}

void launchRoute(PlayLayer* pl) {
    auto& s=state();
    auto& p=job.planner;
    ++p.trials;
    job.flat=job.lostSecond=false;
    job.transition=-1;
    if(job.verify==1) job.trace.clear();
    job.compared=0;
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
    } else {
        // Trial prefixes have already been injected. Reuse their queue storage.
        // Full verification always rebuilds input metadata from tick zero.
        if(job.verify || p.trials==1) s.queue.clear();
        auto common=std::min(s.queue.size(),p.current.size());
        for(std::size_t i=0;i<common;++i)
            if(s.queue[i].time!=p.current[i]) {common=i; break;}
        s.queue.resize(common);
        s.queue.reserve(p.current.size());
        for(auto i=common;i<p.current.size();++i)
            s.queue.push_back({double(p.current[i]),1,true,i%2==0});
    }
    if(job.verify || !job.checkpoints || job.fromStart) {
        job.fromStart=false;
        return restart();
    }
    // Checkpoints can accelerate exploration only. The two final runs never use them.
    // Branches may have different prefixes at the same tick.
    auto& anchors=job.anchors;
    for(auto it=anchors.rbegin();it!=anchors.rend();++it) {
        if(job.tolerance.active() && it->tick>=job.tolerance.base[job.tolerance.index]-2) continue;
        if(!it->matches(s.queue) || (p.check && it->tick>=p.horizon())) continue;
        // Let resetLevel restore the matching snapshot in one pass. Never
        // replace a checkpoint already owned by the player or another mod.
        CheckpointObject* snapshot=it->checkpoint;
        auto list=pl->m_checkpointArray;
        bool direct=list && list->count()==0;
        s.loadedCheckpoint=nullptr;
        if(direct) list->addObject(snapshot);
        restart();
        if(direct) list->removeObject(snapshot);
        if(s.loadedCheckpoint!=snapshot) {
            s.resetting=true;
            pl->loadFromCheckpoint(snapshot);
            s.resetting=false;
        }
        if(it->dual!=pl->m_gameState.m_isDualMode || !pl->m_player1 || !pl->m_player2 || !it->player[0].sameMode(pl->m_player1) ||
           (pl->m_gameState.m_isDualMode && !it->player[1].sameMode(pl->m_player2))) {
            job.anchors.clear();
            restart();
            return;
        }
        it->player[0].applyTo(pl->m_player1);
        if(pl->m_gameState.m_isDualMode) it->player[1].applyTo(pl->m_player2);
        job.flight=it->flight;
        s.tick=job.lastAnchor=job.anchorTick=it->tick;
        s.next=it->prefix.size();
        return;
    }
    restart();
}

void nextRoute(PlayLayer* pl) {
    auto& p=job.planner;
    if(p.probe()) return launchRoute(pl);
    while(!job.seeds.empty()) {
        auto e=std::move(job.seeds.back());
        job.seeds.pop_back();
        p.edit=-1;
        if(p.accept(std::move(e))) return launchRoute(pl);
    }
    if(p.next()) return launchRoute(pl);
    stopBusy("No verified path found. Nothing saved.");
}

void checkTiming(PlayLayer* pl,bool rejected=false) {
    auto& t=job.tolerance;
    auto& p=job.planner;
    bool segment=job.segmentDeath!=0;
    bool ready=segment && (!t.active() || t.until()+8>=job.segmentDeath);
    if(!rejected && !ready && t.active() && t.trial(p.current)) return launchRoute(pl);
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
        // Backtrack to the problem input, not the finish. Preserve the
        // remainder for nearby retimings before trying the other branches.
        p.push(p.current,p.current[t.index]+1,false,0);
        // Start on the side opposite the failing perturbation, leaving
        // room for both neighbours instead of walking one tick at a time.
        int direction=t.variant%2==0?1:-1;
        for(int distance:{-1,1,-6,6,-3,3}) {
            int delta=direction*distance;
            auto e=p.current;
            e[t.index]+=delta;
            if(route::human(e) && !p.visited.contains(e)) {
                if(job.seeds.size()>=48) job.seeds.erase(job.seeds.begin());
                job.seeds.push_back(std::move(e));
            }
        }
        return nextRoute(pl);
    }
    if(job.independent && !job.second && !job.partner.current.empty()) {
        job.select(true);
        t={};
        t.begin(p.current);
        return checkTiming(pl);
    }
    job.select(false);
    job.verifyStart=Clock::now();
    job.verify=1;
    launchRoute(pl);
}

void saveRoute(PlayLayer* pl) {
    auto& s=state();
    Run run;
    run.inputs=s.queue;
    run.end=s.tick;
    run.completed=run.imported=true;
    auto dir=saveDir()/"importar";
    std::error_code ec;
    std::filesystem::create_directories(dir,ec);
    if(ec) return stopBusy("Could not create macro folder");
    auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto file=dir/fmt::format("Pathfinder-{}-{}.afw.json",pl->m_level->m_levelID.value(),stamp);
    auto data=runJson(run).dump(matjson::NO_INDENTATION);
    auto tmp=file;
    tmp += ".tmp";
    if(!utils::file::writeString(utf(tmp),data).isOk()) {
        std::filesystem::remove(tmp,ec);
        return stopBusy("Export failed. Nothing saved.");
    }
    std::filesystem::rename(tmp,file,ec);
    if(ec) {std::filesystem::remove(tmp,ec); return stopBusy("Could not save macro");}
    stopBusy("Verified path saved in Macros");
}
} // namespace

void clearRoute() {job=Job{};}

void startRouteSearch(PlayLayer* pl) {
    clearRoute();
    job.start=Clock::now();
    job.independent=pl->m_level->m_twoPlayerMode;
    job.checkpoints=Mod::get()->getSettingValue<bool>("checkpoints");
    auto& s=state();
    job.seeds.emplace_back();
    auto const& source=s.analyzed.inputs.empty()?s.last:s.analyzed;
    if(!source.inputs.empty() && source.inputs.size()<=20000) {
        if(job.independent) {
            auto two=seed(source,false,true);
            if(route::human(two)) job.partner.current=job.partner.guide=two;
        }
        job.seeds.push_back(seed(source,false));
        job.planner.guide=job.seeds.back();
        if(!s.analyzed.inputs.empty()) job.seeds.push_back(seed(source,true));
    }
    nextRoute(pl);
}


void routeCollision(bool second) {job.lostSecond=second;}

void sampleFlight(PlayLayer* pl,int tick) {
    auto a=pl->m_player1;
    if(!a || job.flat) return;
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    if(a->m_wasTeleported || dashing(a) ||
       (dual && (pl->m_player2->m_wasTeleported || dashing(pl->m_player2))))
        job.transition=tick;
    job.flat |= job.flight[0].flat(tick,a->getPositionY(),a->m_isShip && !a->m_isOnGround && !dashing(a) && !a->m_wasTeleported);
    if(dual) {
        auto b=pl->m_player2;
        if(job.flight[1].flat(tick,b->getPositionY(),b->m_isShip && !b->m_isOnGround && !dashing(b) && !b->m_wasTeleported))
            job.flat=job.lostSecond=true;
    } else job.flight[1]={};
}

void stepRoute() {
    auto pl=PlayLayer::get();
    if(!pl) return stopBusy("Level closed. Nothing saved.");
    auto& s=state();
    auto& p=job.planner;
    auto a=pl->m_player1;
    if(!a) return stopBusy("Player unavailable");
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    sampleFlight(pl,s.tick);
    job.maxTick=std::max(job.maxTick,s.tick);
    if(!job.tolerance.active() && !job.verify && (s.tick>=job.maxTick || s.tick%24==0)) {
        float fraction=std::clamp(pl->getCurrentPercent()/100.f,0.f,.99f);
        if(fraction>job.best) {
            job.best=fraction;
            job.trend.observe(std::chrono::duration<double>(Clock::now()-job.start).count(),job.best);
        }
    }
    bool failed=s.dead || job.flat;
    if(job.verify && !failed) {
        RouteFrame f{s.tick,dual,motion(a),dual?motion(pl->m_player2):Motion{}};
        if(job.verify==1) job.trace.push_back(f);
        else if(job.compared>=job.trace.size() || job.trace[job.compared++]!=f ||
                (s.completed && job.compared!=job.trace.size())) {
            job.lostSecond=dual && job.compared && job.trace[job.compared-1].b!=f.b;
            failed=true;
        }
    }
    auto& t=job.tolerance;
    if(t.active()) {
        if(failed && job.anchorTick) {
            // One failed perturbation does not invalidate all other branches.
            // Confirm it from zero before eliminating a timing.
            job.fromStart=true;
            return launchRoute(pl);
        }
        if(failed || (s.completed && s.tick<p.current[t.index])) {
            if(failed && !job.independent && !job.anchorTick && s.tick>=t.base[t.index]+2)
                p.rejectPrefix(t.base,s.tick);
            return checkTiming(pl,true);
        }
        if(s.completed || s.tick>=t.until()) {
            t.advance();
            return checkTiming(pl);
        }
    }
    if(!failed && !s.completed && !job.verify && p.check && p.finishProbe(s.tick)) {
        return nextRoute(pl);
    }
    if(!failed && !s.completed) {
        // Reuse the last released state before the earliest shifted press
        // across all four timing checks. Never snapshot a shifted input.
        bool nearPress=t.active() && !t.variant && t.index%2==0 &&
            s.tick>=t.base[t.index]-7 && s.tick>=job.lastAnchor+8;
        if((!t.active() || s.tick<t.base[t.index]-2) &&
           !job.verify && !p.check && job.checkpoints && stable(a) &&
           (!dual || stable(pl->m_player2)) && s.next%2==0 &&
           (nearPress || s.tick>=job.lastAnchor+(p.trials>1 && !t.active() && s.tick>=p.parentTick-192?48:96)) &&
           (!job.independent || std::count_if(s.queue.begin(),s.queue.begin()+s.next,[](auto const& e){return e.p1;})%2==0) &&
           pl->m_player2) {
            Anchor snap;
            snap.checkpoint=pl->createCheckpoint();
            if(snap.checkpoint) {
                snap.tick=s.tick;
                snap.flight=job.flight;
                snap.dual=dual;
                snap.prefix.reserve(s.next);
                for(std::size_t i=0;i<s.next;++i)
                    snap.prefix.push_back(2*int(s.queue[i].time)+int(!s.queue[i].p1));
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
                if(anchors.size()>24) {
                    // Keep a checkpoint on the active branch even if we backtracked.
                    if(t.active() && anchors.back().tick>job.lastAnchor) {anchors.pop_back();return;}
                    auto oldest=anchors.begin();
                    if(oldest->tick==job.lastAnchor) ++oldest;
                    anchors.erase(oldest);
                }
            }
        }
        return;
    }
    if(!failed && s.completed && s.next>0) {
        if(!job.verify) {
            job.select(false);
            if(job.independent) {
                auto count=std::size_t(std::count_if(s.queue.begin(),s.queue.begin()+s.next,[](auto const& e){return e.p1;}));
                p.current.resize(count);
                job.partner.current.resize(s.next-count);
                job.partner.check=0;
                t={};
            } else p.current.resize(s.next);
            p.check=0;
            t.begin(p.current);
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
        // Discard inconsistent candidates, then keep searching without snapshots.
        job.verify=0;
        job.checkpoints=false;
        job.anchors.clear();
        p.push(p.current,std::min(job.finishTick,s.tick),false,0);
        return nextRoute(pl);
    }
    if(job.verify) {
        job.verify=0;
        job.checkpoints=false;
        job.anchors.clear();
        p.edit=-1;
    }
    int at=s.dead?s.deathTick:s.tick;
    if(job.anchorTick && at<=job.anchorTick+8) {
        std::erase_if(job.anchors,[&](Anchor const& snap){
            return snap.tick==job.anchorTick && snap.matches(s.queue);
        });
        job.fromStart=true;
        return launchRoute(pl);
    }
    if(!job.independent && !job.anchorTick && s.dead && !p.check && !t.active() && at>0)
        p.rejectPrefix(p.current,at);
    bool channel=job.independent && !p.check && job.channel(job.lostSecond,at);
    if(job.independent && !p.check && job.second!=channel) {
        job.select(channel);
        p.edit=-1;
    }
    auto flight=[](auto player){return player->m_isShip || player->m_isDart || player->m_isSwing;};
    bool air=flight(a) || (dual && flight(pl->m_player2));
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
            t.begin(p.current);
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
    if(job.tolerance.active()) return .9f+.05f*(float(job.timingDone())+.25f*job.tolerance.variant)/job.timingTotal();
    if(job.verify) return .95f+.025f*(job.verify-1+std::min(1.f,float(state().tick)/std::max(1,job.maxTick)));
    return .9f*job.best;
}
std::string routeStatus() {
    auto elapsed=std::chrono::duration<double>(Clock::now()-job.start).count();
    if(job.segmentDeath) return fmt::format("Checking section  {}%\nETA --   -   F6 cancels",int(job.best*100));
    if(job.tolerance.active()) {
        auto count=job.timingDone();
        auto total=job.timingTotal();
        auto seconds=std::chrono::duration<double>(Clock::now()-job.timingStart).count();
        double done=double(count)+.25*job.tolerance.variant;
        double measured=done-job.timingSkipped;
        std::string eta="ETA --";
        if(measured>=2. && seconds>=1.) {
            auto left=std::max(1LL,static_cast<long long>(std::ceil(seconds*(total-done)/measured)));
            eta=fmt::format("ETA {}m {:02d}s",left/60,left%60);
        }
        return fmt::format("Checking timing{}  {} / {}\n{}   -   F6 cancels",
            job.independent?(job.second?" P2":" P1"):"",count+1,total,eta);
    }
    double part=job.verify ? routeProgress() : job.best;
    double remaining=job.trend.estimate(elapsed);
    std::string eta=job.trend.stalled(elapsed) ? "ETA -- (searching)" : "ETA -- (measuring)";
    if(job.verify) {
        double done=job.verify-1+std::min(1.,double(state().tick)/std::max(1,job.maxTick));
        auto duration=std::chrono::duration<double>(Clock::now()-job.verifyStart).count();
        remaining=done>.05 ? duration*(2.-done)/done : 0.;
        eta="ETA -- (measuring)";
    }
    if(remaining>0) {
        auto seconds=std::max(1LL,static_cast<long long>(std::ceil(remaining)));
        eta=fmt::format("ETA {}m {:02d}s",seconds/60,seconds%60);
    }
    auto spent=static_cast<long long>(elapsed);
    return fmt::format("{}  {:.2f}%   -   {}\nElapsed {}m {:02d}s   -   F6 cancels",
        job.verify?"Verifying":"Best route",part*100.,eta,spent/60,spent%60);
}
} // namespace afw
