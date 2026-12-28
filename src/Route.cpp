#include "Session.hpp"
#include "Pathfinder.hpp"
#include "ExactState.hpp"

using namespace geode::prelude;

namespace afw {
namespace {
using route::Clock;
using route::Events;

struct Anchor {
    Ref<CheckpointObject> checkpoint;
    tc::PlayerState player[2];
    int tick=0;
    Events prefix;
    bool dual=false;
    bool matches(Events const& edges) const {
        auto end=std::upper_bound(edges.begin(),edges.end(),tick);
        return std::equal(prefix.begin(),prefix.end(),edges.begin(),end);
    }
};
struct Job {
    route::Planner planner;
    route::Flight flight[2];
    std::vector<Events> seeds;
    std::vector<Anchor> anchors;
    Clock::time_point start,verifyStart;
    route::Trend trend;
    int lastAnchor=0;
    int verify=0, finishTick=0, anchorTick=0, maxTick=0;
    bool flat=false, checkpoints=false;
    float best=0;
} job;

Events seed(Run const& run,bool center) {
    Events out;
    auto const& results=state().results;
    for(auto const& input:run.inputs) {
        if(!input.p1 || input.button!=1 || !std::isfinite(input.time) ||
           input.time<0 || input.time>1.e8 || input.down!=(out.size()%2==0)) return {};
        double t=input.time;
        if(center) {
            auto it=std::lower_bound(results.begin(),results.end(),t,
                [](Result const& r,double x){return r.time<x;});
            for(;it!=results.end() && it->time==t;++it) {
                if(!it->p1 || it->down!=input.down || !it->valid() || it->stale || !it->tag.empty()) continue;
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
    job.flat=false;
    job.flight[0]=job.flight[1]={};
    job.anchorTick=job.lastAnchor=0;
    s.queue.clear();
    for(int tick:p.current)
        s.queue.push_back({double(tick),1,true,s.queue.size()%2==0});
    restart();
    if(job.verify || !job.checkpoints) return;
    // Checkpoints can accelerate exploration only. The two final runs never use them.
    // Branches may have different prefixes at the same tick.
    auto& anchors=job.anchors;
    for(auto it=anchors.rbegin();it!=anchors.rend();++it) {
        if(!it->matches(p.current) || (p.check && it->tick>=p.horizon())) continue;
        s.resetting=true;
        pl->loadFromCheckpoint(it->checkpoint);
        s.resetting=false;
        if(it->dual!=pl->m_gameState.m_isDualMode || !pl->m_player1 || !pl->m_player2 || !it->player[0].sameMode(pl->m_player1) ||
           (pl->m_gameState.m_isDualMode && !it->player[1].sameMode(pl->m_player2))) {
            job.anchors.clear();
            restart();
            return;
        }
        it->player[0].applyTo(pl->m_player1);
        if(pl->m_gameState.m_isDualMode) it->player[1].applyTo(pl->m_player2);
        s.tick=job.lastAnchor=job.anchorTick=it->tick;
        s.next=it->prefix.size();
        return;
    }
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
    job.checkpoints=Mod::get()->getSettingValue<bool>("checkpoints");
    auto& s=state();
    job.seeds.emplace_back();
    auto const& source=s.analyzed.inputs.empty()?s.last:s.analyzed;
    if(!source.inputs.empty() && source.inputs.size()<=20000) {
        job.seeds.push_back(seed(source,false));
        if(!s.analyzed.inputs.empty()) job.seeds.push_back(seed(source,true));
    }
    nextRoute(pl);
}


void stepRoute() {
    auto pl=PlayLayer::get();
    if(!pl) return stopBusy("Level closed. Nothing saved.");
    auto& s=state();
    auto& p=job.planner;
    auto a=pl->m_player1;
    if(!a) return stopBusy("Player unavailable");
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    job.flat |= job.flight[0].flat(s.tick,a->getPositionY(),a->m_isShip);
    if(dual) {
        auto b=pl->m_player2;
        job.flat |= job.flight[1].flat(s.tick,b->getPositionY(),b->m_isShip);
    } else job.flight[1]={};
    job.maxTick=std::max(job.maxTick,s.tick);
    if(!job.verify && (s.tick>=job.maxTick || s.tick%24==0)) {
        float fraction=std::clamp(pl->getCurrentPercent()/100.f,0.f,.99f);
        if(fraction>job.best) {
            job.best=fraction;
            job.trend.observe(std::chrono::duration<double>(Clock::now()-job.start).count(),job.best);
        }
    }
    bool failed=s.dead || job.flat;
    if(!failed && !s.completed && !job.verify && p.check && s.tick>=p.horizon()) {
        p.observed(true);
        return nextRoute(pl);
    }
    if(!failed && !s.completed) {
        if(!job.verify && !p.check && job.checkpoints && s.next%2==0 &&
           s.tick>=job.lastAnchor+96 &&
           pl->m_player2) {
            Anchor snap;
            snap.checkpoint=pl->createCheckpoint();
            if(snap.checkpoint) {
                snap.tick=s.tick;
                snap.dual=dual;
                snap.prefix.assign(p.current.begin(),p.current.begin()+s.next);
                snap.player[0]=tc::PlayerState::of(a);
                snap.player[1]=tc::PlayerState::of(pl->m_player2);
                job.lastAnchor=s.tick;
                auto& anchors=job.anchors;
                auto at=std::upper_bound(anchors.begin(),anchors.end(),snap.tick,
                    [](int tick,Anchor const& a){return tick<a.tick;});
                anchors.insert(at,std::move(snap));
                if(anchors.size()>24) {
                    // Keep a checkpoint on the active branch even if we backtracked.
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
            p.current.resize(s.next);
            job.verifyStart=Clock::now();
            job.verify=1;
            p.check=0;
            return launchRoute(pl);
        }
        if(s.next==p.current.size() && job.verify==1) {
            job.finishTick=s.tick;
            job.verify=2;
            return launchRoute(pl);
        }
        if(s.next==p.current.size() && job.verify==2 && s.tick==job.finishTick)
            return saveRoute(pl);
        return stopBusy("Inconsistent finish. Nothing saved.");
    }
    if(job.verify) {
        job.verify=0;
        job.checkpoints=false;
        job.anchors.clear();
        p.edit=-1;
    }
    int at=s.dead?s.deathTick:s.tick;
    if(job.anchorTick && at<=job.anchorTick+8) {
        job.anchors.clear();
        return launchRoute(pl);
    }
    if(p.check) p.observed(at>p.horizon());
    else {
        auto flight=[](auto player){return player->m_isShip || player->m_isDart || player->m_isSwing;};
        p.failed(at,flight(a) || (dual && flight(pl->m_player2)));
    }
    nextRoute(pl);
}

float routeProgress() {
    if(job.verify) return .9f+.05f*(job.verify-1+std::min(1.f,float(state().tick)/std::max(1,job.maxTick)));
    return .9f*job.best;
}
std::string routeStatus() {
    auto elapsed=std::chrono::duration<double>(Clock::now()-job.start).count();
    double part=job.verify ? routeProgress() : job.best;
    double remaining=job.trend.estimate(elapsed);
    std::string eta=job.trend.stalled(elapsed) ? "Trying alternatives" : "Estimating";
    if(job.verify) {
        double done=job.verify-1+std::min(1.,double(state().tick)/std::max(1,job.maxTick));
        auto duration=std::chrono::duration<double>(Clock::now()-job.verifyStart).count();
        remaining=done>.05 ? duration*(2.-done)/done : 0.;
        eta="Estimating";
    }
    if(remaining>0) {
        auto seconds=std::max(1LL,static_cast<long long>(std::ceil(remaining)));
        eta=fmt::format("ETA {}m {:02d}s",seconds/60,seconds%60);
    }
    auto spent=static_cast<long long>(elapsed);
    return fmt::format("{}  {}%   -   {}\nElapsed {}m {:02d}s   -   F6 cancels",
        job.verify?"Verifying":"Best route",int(part*100),eta,spent/60,spent%60);
}
} // namespace afw
