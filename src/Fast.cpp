#include "Session.hpp"
#include "ExactState.hpp"

using namespace geode::prelude;

// Arranque desde un checkpoint justo antes del click (solo modo juego), verificado contra una pasada completa.
namespace afw {
namespace {
struct Fast {
    struct Snap { CCPoint p1, p2; double v1 = 0, v2 = 0; bool u1 = false, u2 = false, set = false;
        bool dual = false;
        int flags[2]{};
        float size[2]{};
        double gravity[2]{},speed[2]{};
        bool same(Snap const& b, bool strict=true) const {
            auto close = [](CCPoint a, CCPoint b) {
                float x = a.x-b.x, y = a.y-b.y;
                return x==0.f && y==0.f;
            };
            // A queued jump can change the input latch before any physical
            // response. Only ignore that bit when comparing visible motion.
            const int mask=strict ? -1 : ~(1<<8);
            return set && b.set && dual == b.dual &&
                close(p1,b.p1) && gravity[0]==b.gravity[0] && speed[0]==b.speed[0] && size[0]==b.size[0] && v1==b.v1 && u1==b.u1 && ((flags[0]^b.flags[0]) & mask)==0 &&
                (!dual || (close(p2,b.p2) && gravity[1]==b.gravity[1] && speed[1]==b.speed[1] && size[1]==b.size[1] && v2==b.v2 && u2==b.u2 && ((flags[1]^b.flags[1]) & mask)==0));
        } };
    // A local checkpoint is scoped to one preceding timing, never shared
    // by two different branches of the note search.
    struct Branch {
        Ref<CheckpointObject> cp;
        tc::PlayerState state[2];
        int tick = 0, boundary = 0, capture = 0;
        std::vector<Snap> prefix;
        bool replay = false, late = false;
        size_t input=SIZE_MAX,follow=SIZE_MAX,variant=SIZE_MAX;
        int div=0;
    } branch, inner, middle, probe;
    Branch nearWindow;
    int nearMatched=0;
    Branch& activeBranch() {return inner.replay?inner:middle.replay?middle:branch;}
    // Bounded look-ahead of snapshots for a loaded analysis. They are
    // captured anew, never loaded from disk, and require a full check.
    std::vector<Branch> planned;
    size_t priorAt=0;
    int cap=0;
    bool probeReplay=false;
    int probeMatched=0;
    std::vector<Snap> ref;             // estado del jugador por frame, pasada completa
    int same = 0;
    Ref<CheckpointObject> prev;        // si el nuevo no repite igual, se vuelve a este
    int prevTick = 0;
    tc::PlayerState state[2], pendingState[2], prevState[2];
    Ref<CheckpointObject> cp, pending;
    int cpTick = 0, pendingTick = 0;
    bool checking = false, bad = false, compared = false;
    unsigned channels=63;
    bool checkpoints = false, rejoin = false, jumpOnly=false;
    int target = 0;
} f;


// frame donde conviene guardar: antes del rango de prueba y sin botones apretados
// Last point at which all channels were released. Search backwards
// over the unchanged prefix, including overlapping two-player holds.
int releasedTarget(std::vector<Input> const& in,size_t stop,int t) {
    unsigned seen=0;
    for(size_t i=stop;i-->0;) {
        auto const& q=in[i];
        if(q.time>t || q.button<1 || q.button>3) continue;
        unsigned bit=1u<<((q.p1?0:3)+q.button-1);
        if(seen&bit) continue;
        if(q.down) {
            t=int(q.time)-5;
            seen=0;
        } else if(((seen|=bit)&f.channels)==f.channels) break;
    }
    return t;
}
int wanted() {
    auto& s = state();
    auto const& in = s.macro.inputs;
    int t=int(std::floor(in[s.index].time+double(s.search->lo)/s.div))-9;
    return releasedTarget(in,s.index,t);
}
} // namespace

void fastClear() {
    f = {};
    state().retryRoute=false;
    f.cap=measureLimit();
    auto const& run=state().macro.inputs;
    // Map probes may add P2 even when the source recording never does.
    // Include both possible probe buttons even when absent from the macro.
    f.channels=state().probeBoth?9u:1u;
    for(auto const& e:run)
        if(e.button>=1 && e.button<=3) f.channels|=1u<<((e.p1?0:3)+e.button-1);
    f.jumpOnly=!state().probeBoth && !run.empty() &&
        std::all_of(run.begin(),run.end(),[](auto const& e){return e.p1 && e.button==1;});
    f.checkpoints = PlayLayer::get() && Mod::get()->getSettingValue<bool>("checkpoints");
    f.rejoin = Mod::get()->getSettingValue<bool>("rejoin");
}
bool fastChecking() { return f.checking; }

// cada frame de fisica: guarda la referencia, verifica el checkpoint o detecta que volvio al recorrido original
void fastTick() {
    auto& s = state();
    if (s.dead || s.mode != Mode::Analyze || s.phase == 9 || (s.phase >= 3 && s.phase <= 4) || (s.phase == 6 && !s.alignReference)) return;
    auto tracking=[&](Fast::Branch const& b) {
        return s.phase==2 && b.cp && s.tick>b.tick && s.tick<=b.boundary &&
               (b.replay || b.prefix.size()<std::size_t(b.boundary-b.tick));
    };
    // Before the last modified input, these trials cannot rejoin.
    // Always keep checkpoint verification and the full branch prefix.
    if (!f.checking && !(f.nearWindow.replay && f.nearMatched<8) && (s.phase==0 || s.phase==2 || s.phase==7) &&
        (!f.rejoin || s.tick<=s.settle+2) &&
        !(s.phase==7 && f.probeReplay && f.probeMatched<8) &&
        !(s.phase==2 && f.branch.cp && s.tick>f.branch.tick && s.tick<=f.branch.boundary) &&
        !tracking(f.inner) && !tracking(f.middle)) {
        f.same=0;
        return;
    }
    auto layer = activeLayer();
    if (!layer || !layer->m_player1 || !layer->m_player2) return;
    auto a = layer->m_player1;
    auto b = layer->m_player2;
    Fast::Snap now{a->getPosition(), b->getPosition(), a->m_yVelocity, b->m_yVelocity,
        a->m_isUpsideDown, b->m_isUpsideDown, true};
    auto flags = [](PlayerObject* p) {
        return int(p->m_isShip) | (int(p->m_isDart)<<1) | (int(p->m_isRobot)<<2) |
            (int(p->m_isSwing)<<3) | (int(p->m_isBird)<<4) | (int(p->m_isBall)<<5) |
            (int(p->m_isSpider)<<6) | (int(p->m_isOnGround)<<7) |
            (int(bool(p->m_jumpBuffered))<<8) | (int(p->m_isDashing)<<9) |
            (int(p->m_wasTeleported)<<10) | (int(p->m_isOnSlope)<<11) | (int(p->m_wasOnSlope)<<12);
    };
    now.dual = layer->m_gameState.m_isDualMode;
    now.size[0]=a->m_vehicleSize; now.size[1]=b->m_vehicleSize;
    auto physics=[&]<class P>(P* player,int i) {
        if constexpr(requires { double(player->m_gravity); }) now.gravity[i]=double(player->m_gravity);
        if constexpr(requires { double(player->m_playerSpeed); }) now.speed[i]=double(player->m_playerSpeed);
        else if constexpr(requires { double(player->m_speedMultiplier); }) now.speed[i]=double(player->m_speedMultiplier);
    };
    physics(a,0);
    if(now.dual)physics(b,1);
    now.flags[0] = flags(a);
    if (now.dual) now.flags[1] = flags(b);
    auto& branch = f.activeBranch();
    if(s.phase==2 && !f.branch.replay) for(auto b:{&f.inner,&f.middle})
        if(tracking(*b) && b->prefix.size()==std::size_t(s.tick-b->tick-1))
            b->prefix.push_back(now);
    if (s.phase == 2 && branch.cp && s.tick > branch.tick && s.tick <= branch.boundary) {
        if (!branch.replay) branch.prefix.push_back(now);
        else {
            auto k = static_cast<size_t>(s.tick-branch.tick-1);
            if (k >= branch.prefix.size() || !now.same(branch.prefix[k])) s.retryRoute = true;
        }
    }
    size_t t = static_cast<size_t>(s.tick);
    if (s.phase == 5 || s.alignReference) {
        if (f.ref.size() <= t) f.ref.resize(t + 1);
        f.ref[t] = now;
        return;
    }
    bool match = t < f.ref.size() && now.same(f.ref[t]);
    if(f.nearWindow.replay && f.nearMatched<8) {
        if(!match || s.tick!=f.nearWindow.tick+f.nearMatched+1) s.retryRoute=true;
        ++f.nearMatched;
    }
    if(s.phase==7 && f.probeReplay && f.probeMatched<8) {
        if(!match) s.retryRoute=true;
        ++f.probeMatched;
    }
    if (f.checking) { f.compared=true; if (!match) f.bad = true; return; }
    bool motion = match || ((s.phase==1 || s.phase==8 || s.phase==10) &&
        t < f.ref.size() && now.same(f.ref[t],false));
    if (s.phase == 10 && s.tick > static_cast<int>(s.tapEnd) && s.tick <= s.trialEnd &&
        t < f.ref.size() && f.ref[t].set && !motion) s.results.back().holdChanged = true;
    if ((s.phase == 1 || s.phase == 8) && s.tick <= s.trialEnd) {
        bool known = t < f.ref.size() && f.ref[t].set;
        if (s.phase == 1 && known && s.tick > static_cast<int>(s.macro.inputs[s.index].time))
            s.buffer.omitted(s.tick, motion);
        if (s.phase == 8) {
            s.buffer.held(s.tick, motion);
            // An immediate change is just another timed input. Allow a
            // delayed response to finish the trial before classifying it.
            if (!s.buffer.joining && !s.buffer.consistent && !s.buffer.delayed()) s.converged = true;
        }
    }
    if ((s.phase > 2 && s.phase != 7 && s.phase != 8 && s.phase != 10) || !f.rejoin || s.referenceThrough<s.trialEnd || s.tick <= s.settle + 2) { f.same = 0; return; }
    f.same = match ? f.same + 1 : 0;
    if (f.same >= 12) s.converged = true;
}

// despues de cada update: toma el checkpoint
void fastStep() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if(f.nearWindow.replay && (s.dead || s.completed) && f.nearMatched<8)
        s.retryRoute=true;
    if (s.phase == 2 && f.branch.replay && s.dead && s.deathTick <= f.activeBranch().boundary)
        s.retryRoute = true;
    if(s.phase==7 && f.probeReplay && s.dead && s.deathTick<=f.probe.tick+8)
        s.retryRoute=true;
    if (!f.checkpoints || !pl || !pl->m_player1 || !pl->m_player2 || s.dead || f.ref.empty() || s.retryRoute) return;
    auto released=[&] {
        if(!s.pending[0].empty() || !s.pending[1].empty()) return false;
        if(f.jumpOnly) {
            auto count=std::min(s.next,s.queue.size());
            return !count || !s.queue[count-1].down;
        }
        unsigned remaining=f.channels;
        for(size_t i=std::min(s.next,s.queue.size());remaining && i-->0;) {
            auto const& q=s.queue[i];
            if(q.button<1 || q.button>3) continue;
            unsigned bit=1u<<((q.p1?0:3)+q.button-1);
            if(!(remaining&bit)) continue;
            if(q.down) return false;
            remaining&=~bit;
        }
        return true;
    };
    if(!s.mapOnly && !s.quick && (s.phase==5 || s.alignReference || f.checking) &&
       !f.bad && f.planned.size()<24) {
        // Plan from the actual input timeline, including first analyses.
        // A saved result can be sparse or use a different profile.
        while(f.priorAt<s.macro.inputs.size()) {
            auto const& r=s.macro.inputs[f.priorAt];
            if(!r.down || !std::isfinite(r.time) || r.time<1 || r.time>1.e8) {
                ++f.priorAt;
                continue;
            }
            int target=int(r.time)-f.cap-9;
            if(s.tick<target) break;
            ++f.priorAt;
            if(s.tick>=target+4 || s.tick<=f.cpTick+24 ||
               (!f.planned.empty() && s.tick<=f.planned.back().tick+24)) continue;
            if(!released()) continue;
            auto& snap=f.planned.emplace_back();
            snap.tick=s.tick;
            snap.cp=pl->createCheckpoint();
            if(!snap.cp) {f.planned.pop_back();continue;}
            snap.state[0]=tc::PlayerState::of(pl->m_player1);
            snap.state[1]=tc::PlayerState::of(pl->m_player2);
            break;
        }
    }
    // For wide searches, the main checkpoint must precede the earliest
    // offset. Cache one closer released approach to the unchanged centre.
    // Require eight consecutive reference samples before the first edit.
    auto& localSnap=f.nearWindow;
    if(s.phase==0 && !s.quick && !s.retryRoute && s.search && !localSnap.cp &&
       s.referenceThrough>=s.trialEnd && s.search->lo<=-8*s.div &&
       !f.bad && s.tick>=f.cpTick+4 && !s.converged) {
        int target=int(s.macro.inputs[s.index].time)-12;
        if(s.tick<=target && s.tick>=target-3 && s.tick<int(f.ref.size()) &&
           f.ref[s.tick].set && (s.cache.lo>=s.cache.hi ||
           (s.queue[s.cache.lo].time>=s.tick+8 && s.macro.inputs[s.cache.lo].time>=s.tick+8)) &&
           released()) {
            if(auto cp=pl->createCheckpoint()) {
                localSnap.cp=cp;localSnap.input=s.index;localSnap.tick=s.tick;
                localSnap.state[0]=tc::PlayerState::of(pl->m_player1);
                localSnap.state[1]=tc::PlayerState::of(pl->m_player2);
            }
        }
    }
    // Roll forward through a long open interval. Only capture an unmodified
    // prefix, with all inputs released, at least eight ticks before the tap.
    if(s.phase==7 && s.referenceThrough>=s.trialEnd && !s.converged) {
        int press=s.probes[s.probeAt].press;
        if(s.tick>=press-11 && s.tick<=press-8 && s.tick>std::max(f.cpTick,f.probe.tick)+24) {
            if(!released()) return;
            f.probe.cp=pl->createCheckpoint();
            f.probe.tick=s.tick;
            f.probe.state[0]=tc::PlayerState::of(pl->m_player1);
            f.probe.state[1]=tc::PlayerState::of(pl->m_player2);
            f.probeReplay=false;
        }
        return;
    }
    auto& branch = f.branch;
    // Capture a released approach for medium offsets on wide searches
    // and another for the four nearest ticks. Replay must match the full
    // unedited prefix, including the state before the earliest input.
    if(s.phase==2 && s.search && branch.cp && !branch.replay && !branch.late &&
       !s.repeatStart && s.search->mode!=Precision::Fast) {
        auto capture=[&](Fast::Branch& snap,int distance) {
            if(snap.cp || s.search->offset < -distance*s.div) return;
            int boundary=int(std::floor(s.macro.inputs[s.follow].time))-distance;
            if(s.tick<boundary-11 || s.tick>boundary-8 || s.tick<branch.tick+4 || !released()) return;
            if(auto cp=pl->createCheckpoint()) {
                snap.cp=cp;snap.tick=s.tick;snap.boundary=boundary;
                snap.prefix.clear();
                snap.state[0]=tc::PlayerState::of(pl->m_player1);
                snap.state[1]=tc::PlayerState::of(pl->m_player2);
            }
        };
        if(s.search->lo<=-12*s.div && (s.search->mode==Precision::Max || s.search->mode==Precision::Deep))
            capture(f.middle,8);
        capture(f.inner,4);
    }
    // Promote only after reproducing the entire first checkpoint trace.
    // All remaining positive offsets share the approach to nominal time.
    if(s.phase==2 && branch.replay && !f.inner.replay && !f.middle.replay && !branch.late && s.search &&
       s.search->side==1 && s.search->offset>0 && s.tick>=branch.boundary &&
       !s.repeatStart && (s.search->mode==Precision::Max || s.search->mode==Precision::Deep)) {
        int nominal=int(std::floor(s.macro.inputs[s.follow].time));
        if(s.tick>=nominal-11 && s.tick<=nominal-8 && released()) {
            if(auto cp=pl->createCheckpoint()) {
                branch.cp=cp;
                branch.tick=s.tick;
                branch.boundary=nominal;
                branch.capture=nominal-8;
                branch.prefix.clear();
                branch.replay=false;
                branch.late=true;
                branch.state[0]=tc::PlayerState::of(pl->m_player1);
                branch.state[1]=tc::PlayerState::of(pl->m_player2);
            }
        }
    }
    if (s.phase == 2 && s.search && !branch.cp && !s.repeatStart &&
        s.tick >= branch.capture-3 && s.tick <= branch.capture && s.tick > f.cpTick+8) {
        // Snapshot only with all buttons released. The trace to the first
        // possible changed input must be reproduced on every subsequent run.
        if(!released()) return;
        branch.cp = pl->createCheckpoint();
        branch.tick = s.tick;
        branch.state[0] = tc::PlayerState::of(pl->m_player1);
        branch.state[1] = tc::PlayerState::of(pl->m_player2);
    }
    if (s.phase == 0 && !f.checking && !f.pending && s.search && s.search->offset == 0) {
        int t = f.target;
        if (t > f.cpTick + 24 && s.tick >= t &&
            s.tick < int(std::floor(s.macro.inputs[s.index].time+double(s.search->lo)/s.div)) && released()) {
            f.pending = pl->createCheckpoint();
            f.pendingTick = s.tick;
            f.pendingState[0] = tc::PlayerState::of(pl->m_player1);
            f.pendingState[1] = tc::PlayerState::of(pl->m_player2);
        }
        if(s.referenceThrough>=s.trialEnd && (f.pending || t<=f.cpTick+24))
            s.converged=true;
    }
}

// el nuevo checkpoint pasa a ser el actual, pero primero se comprueba
bool fastPromote() {
    if (!f.pending) return false;
    f.prev = f.cp;
    f.prevTick = f.cpTick;
    for (int i = 0; i < 2; ++i) { f.prevState[i] = f.state[i]; f.state[i] = f.pendingState[i]; }
    f.cp = f.pending;
    f.cpTick = f.pendingTick;
    f.pending = nullptr;
    f.checking = true;
    f.compared=false;
    f.bad = false;
    return true;
}

// fin de la pasada de comprobacion: si no repite igual, se descarta
void fastVerify(bool died) {
    f.checking = false;
    bool ok = f.compared && !died && !f.bad;
    if(!ok) f.planned.clear();
    if (!ok) { // queda el anterior; se intenta otro checkpoint mas adelante
        f.cp = f.prev;
        for (int i = 0; i < 2; ++i) f.state[i] = f.prevState[i];
        int failed = f.cpTick;
        f.cpTick = f.cp ? f.prevTick : failed;
    } // vuelve a empezar desde el inicio
}

// reinicia desde el checkpoint si hay uno valido
void fastRestart() {
    auto& s = state();
    auto pl = PlayLayer::get();
    f.pending = nullptr;
    f.same = 0;
    auto& localSnap=f.nearWindow;
    bool badNear=s.retryRoute && localSnap.replay;
    if(badNear || localSnap.input!=s.index || (s.phase!=0 && s.phase!=2) || f.bad) localSnap.cp=nullptr;
    localSnap.replay=false;
    f.nearMatched=0;
    auto& branch = f.branch;
    f.inner.replay=f.middle.replay=false;
    // The centred offset may come from the reference cache. Capture the
    // unchanged approach on the first physical trial, even in that case.
    if (s.phase!=2 || s.retryRoute || s.repeatStart || !s.search->offset ||
        branch.input!=s.index || branch.follow!=s.follow ||
        branch.variant!=s.counts.size() || branch.div!=s.div) {
        f.inner.cp=nullptr;f.middle.cp=nullptr;f.inner.prefix.clear();f.middle.prefix.clear();
        branch.late=false;
        branch.input=s.phase==2?s.index:SIZE_MAX;
        branch.follow=s.follow; branch.variant=s.counts.size(); branch.div=s.div;
        branch.cp = nullptr;
        branch.prefix.clear();
        branch.replay = false;
        if (s.phase == 2) {
            branch.boundary = static_cast<int>(s.macro.inputs[s.follow].time + double(s.search->lo)/s.div);
            branch.capture=branch.boundary-8;
            auto end=std::upper_bound(s.queue.begin(),s.queue.end(),branch.capture,
                [](int tick,Input const& e){return tick<e.time;});
            int target=releasedTarget(s.queue,std::size_t(end-s.queue.begin()),branch.capture);
            // Bound the trace we compare on every restore.
            if(target>=branch.boundary-240) branch.capture=target;
        }
    }
    if(s.retryRoute && s.phase==7) f.probe={};
    f.probeReplay=false;
    f.probeMatched=0;
    s.retryRoute = false;
    if (s.phase == 0 && f.checkpoints && !f.checking && s.search && s.search->offset == 0)
        f.target = wanted();
    // A verified reference already covered this unmodified centre. If
    // the target is too close to capture a new checkpoint, a reset can
    // only reproduce the reference. Leave new and pending anchors alone.
    if(s.phase==0 && !f.checking && f.checkpoints && !f.pending && s.search &&
       !s.search->offset && s.referenceThrough>=s.trialEnd && f.target<=f.cpTick+24 &&
       s.cache.key.edits[0].first==0) {
        s.tick=s.trialEnd;
        s.dead=s.completed=s.converged=false;
        s.deathTick=-1;
        s.cache.hit=true;
        return;
    }
    if(!s.quick && s.phase==0 && !f.checking && f.checkpoints && s.search &&
       !s.search->offset && s.referenceThrough>=s.trialEnd && !f.planned.empty()) {
        std::erase_if(f.planned,[](auto const& snap){return snap.tick<f.target;});
        if(!f.planned.empty() && f.planned.front().tick<f.target+4 &&
            f.planned.front().tick>f.cpTick+24 && f.planned.front().cp) {
            auto& snap=f.planned.front();
            f.pending=snap.cp;
            f.pendingTick=snap.tick;
            for(int i=0;i<2;++i) f.pendingState[i]=snap.state[i];
            f.planned.erase(f.planned.begin());
            s.tick=s.trialEnd;
            s.dead=s.completed=s.converged=false;
            s.deathTick=-1;
            s.cache.hit=true;
            return;
        }
    }
    // The held press may start before the current checkpoint. Use only
    // an earlier verified snapshot, never one after the removed release.
    bool previous = s.phase == 8 && f.cpTick >= static_cast<int>(s.buffer.start) &&
        f.prev && f.prevTick < static_cast<int>(s.buffer.start);
    int tick = previous ? f.prevTick : f.cpTick;
    auto* snapshot = previous ? f.prevState : f.state;
    bool use = f.checkpoints && pl && f.cp && (s.phase < 3 || s.phase == 10 ||
        (s.phase == 8 && tick < static_cast<int>(s.buffer.start)) ||
        (s.phase == 7 && tick < s.probes[s.probeAt].press));
    CheckpointObject* chosen = previous ? f.prev : f.cp;
    if (s.phase == 2 && s.search->offset && branch.cp && int(branch.prefix.size()) != branch.boundary-branch.tick) {
        branch.cp=nullptr;
        branch.prefix.clear();
        f.inner.cp=nullptr;f.middle.cp=nullptr;f.inner.prefix.clear();f.middle.prefix.clear();
        branch.replay=false;
    }
    if (s.phase == 2 && !s.repeatStart && branch.cp && s.search->offset &&
        int(branch.prefix.size()) == branch.boundary - branch.tick && branch.prefix.size() >= 8) {
        auto usable=[&](Fast::Branch const& b,int distance){
            return b.cp && s.search->offset<0 && s.search->offset>=-distance*s.div &&
                b.prefix.size()>=8 && int(b.prefix.size())==b.boundary-b.tick;
        };
        f.inner.replay=usable(f.inner,4);
        f.middle.replay=!f.inner.replay && usable(f.middle,8);
        auto& source=f.activeBranch();
        chosen=source.cp;
        branch.replay=true;
        use=true;
        tick=source.tick;
        snapshot=source.state;
    }
    if(s.phase==7 && pl && f.checkpoints && f.probe.cp && f.probe.tick>tick &&
       f.probe.tick+8<=s.probes[s.probeAt].press) {
        chosen=f.probe.cp;
        tick=f.probe.tick;
        snapshot=f.probe.state;
        use=f.probeReplay=true;
    }
    if((s.phase==0 || (s.phase==2 && !s.repeatStart && !branch.replay)) &&
       pl && f.checkpoints && localSnap.cp && !f.checking && !s.quick &&
       s.search && (s.search->offset || s.phase==2) && localSnap.tick>tick && s.referenceThrough>=s.trialEnd &&
       s.cache.lo<s.cache.hi && s.queue[s.cache.lo].time>=localSnap.tick+8 &&
       s.macro.inputs[s.cache.lo].time>=localSnap.tick+8) {
        chosen=localSnap.cp;tick=localSnap.tick;snapshot=localSnap.state;
        use=localSnap.replay=true;
    }
    // An ordinary checkpoint can be too late for an earlier dual input
    // or a shifted release. Never jump over the event under test.
    if(use && (s.phase==0 || s.phase==2) && s.search) {
        auto key=s.phase==2?s.follow:s.index;
        double at=s.macro.inputs[key].time+double(s.search->offset)/s.div;
        if(tick>=int(std::floor(std::min(at,s.macro.inputs[key].time)))) use=false;
        if(s.phase==2 && !branch.replay && tick>=int(std::floor(s.macro.inputs[s.index].time+
            double(s.cands[s.counts.size()])/s.div))) use=false;
    }
    if(!use) localSnap.replay=false;
    s.loadedCheckpoint = nullptr;
    bool direct=use && pl->m_checkpointArray && pl->m_checkpointArray->count()==0;
    if(direct) pl->m_checkpointArray->addObject(chosen);
    restart();
    if (use) {
        if(direct) pl->m_checkpointArray->removeObject(chosen);
        if (s.loadedCheckpoint != chosen) {
            s.resetting = true;
            pl->loadFromCheckpoint(chosen);
            s.resetting = false;
        }
        if(!pl->m_player1 || !pl->m_player2 || !snapshot[0].sameMode(pl->m_player1) ||
           (pl->m_gameState.m_isDualMode && !snapshot[1].sameMode(pl->m_player2))) {
            if(localSnap.replay) {localSnap.cp=nullptr;localSnap.replay=false;}
            if(f.checking) f.bad=true;
            if(f.probeReplay) f.probe={};
            if(branch.replay){branch.cp=nullptr;f.inner.cp=nullptr;f.middle.cp=nullptr;f.inner.replay=f.middle.replay=false;branch.prefix.clear();}
            branch.replay=f.probeReplay=false;
            return restart();
        }
        snapshot[0].applyTo(pl->m_player1);
        if (snapshot[1].sameMode(pl->m_player2)) snapshot[1].applyTo(pl->m_player2);
        s.tick = tick;
        s.next = std::lower_bound(s.queue.begin(), s.queue.end(), tick + 1,
            [](Input const& in, int tick) { return in.time < tick; }) - s.queue.begin();
    }
}

} // namespace afw
