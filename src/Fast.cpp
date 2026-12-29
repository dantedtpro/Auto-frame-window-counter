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
        bool same(Snap const& b, bool strict=true) const {
            auto close = [](CCPoint a, CCPoint b) {
                float x = a.x-b.x, y = a.y-b.y;
                return x==0.f && y==0.f;
            };
            // A queued jump can change the input latch before any physical
            // response. Only ignore that bit when comparing visible motion.
            const int mask=strict ? -1 : ~(1<<8);
            return set && b.set && dual == b.dual &&
                close(p1,b.p1) && v1==b.v1 && u1==b.u1 && ((flags[0]^b.flags[0]) & mask)==0 &&
                (!dual || (close(p2,b.p2) && v2==b.v2 && u2==b.u2 && ((flags[1]^b.flags[1]) & mask)==0));
        } };
    // A local checkpoint is scoped to one preceding timing, never shared
    // by two different branches of the note search.
    struct Branch {
        Ref<CheckpointObject> cp;
        tc::PlayerState state[2];
        int tick = 0, boundary = 0;
        std::vector<Snap> prefix;
        bool replay = false;
    } branch;
    std::vector<Snap> ref;             // estado del jugador por frame, pasada completa
    int same = 0;
    Ref<CheckpointObject> prev;        // si el nuevo no repite igual, se vuelve a este
    int prevTick = 0;
    tc::PlayerState state[2], pendingState[2], prevState[2];
    Ref<CheckpointObject> cp, pending;
    int cpTick = 0, pendingTick = 0;
    bool checking = false, bad = false;
    bool checkpoints = false, rejoin = false;
    int target = 0;
} f;


// frame donde conviene guardar: antes del rango de prueba y sin botones apretados
int wanted() {
    auto& s = state();
    auto const& in = s.macro.inputs;
    int t = static_cast<int>(in[s.index].time) - measureLimit() - 9;
    for (size_t i = s.index; i-- > 0;) {
        if (in[i].time > t || !in[i].down) continue;
        bool released = false;
        for (size_t k = i + 1; k < in.size() && in[k].time <= t; ++k)
            if (!in[k].down && in[k].p1 == in[i].p1 && in[k].button == in[i].button) released = true;
        if (!released) t = static_cast<int>(in[i].time) - 5;
        break;
    }
    return t;
}
} // namespace

void fastClear() {
    f = {};
    state().retryRoute=false;
    f.checkpoints = PlayLayer::get() && Mod::get()->getSettingValue<bool>("checkpoints");
    f.rejoin = Mod::get()->getSettingValue<bool>("rejoin");
}
bool fastChecking() { return f.checking; }

// cada frame de fisica: guarda la referencia, verifica el checkpoint o detecta que volvio al recorrido original
void fastTick() {
    auto& s = state();
    if (s.dead || s.mode != Mode::Analyze || s.phase == 9 || (s.phase >= 3 && s.phase <= 4) || s.phase == 6) return;
    // Before the last modified input, these trials cannot rejoin.
    // Always keep checkpoint verification and the full branch prefix.
    if (!f.checking && (s.phase==0 || s.phase==2 || s.phase==7) &&
        (!f.rejoin || s.tick<=s.settle+2) &&
        !(s.phase==2 && f.branch.cp && s.tick>f.branch.tick && s.tick<=f.branch.boundary)) {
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
            (int(bool(p->m_jumpBuffered))<<8) | (int(p->m_vehicleSize < .9f)<<9);
    };
    now.dual = layer->m_gameState.m_isDualMode;
    now.flags[0] = flags(a);
    if (now.dual) now.flags[1] = flags(b);
    auto& branch = f.branch;
    if (s.phase == 2 && branch.cp && s.tick > branch.tick && s.tick <= branch.boundary) {
        if (!branch.replay) branch.prefix.push_back(now);
        else {
            auto k = static_cast<size_t>(s.tick-branch.tick-1);
            if (k >= branch.prefix.size() || !now.same(branch.prefix[k])) s.retryRoute = true;
        }
    }
    size_t t = static_cast<size_t>(s.tick);
    if (s.phase == 5) {
        if (f.ref.size() <= t) f.ref.resize(t + 1);
        f.ref[t] = now;
        return;
    }
    bool match = t < f.ref.size() && now.same(f.ref[t]);
    if (f.checking) { if (!match) f.bad = true; return; }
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
    if ((s.phase > 2 && s.phase != 7 && s.phase != 8 && s.phase != 10) || !f.rejoin || s.tick <= s.settle + 2) { f.same = 0; return; }
    f.same = match ? f.same + 1 : 0;
    if (f.same >= 12) s.converged = true;
}

// despues de cada update: toma el checkpoint
void fastStep() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if (s.phase == 2 && f.branch.replay && s.dead && s.deathTick <= f.branch.boundary)
        s.retryRoute = true;
    if (!f.checkpoints || !pl || s.dead || f.ref.empty()) return;
    auto& branch = f.branch;
    if (s.phase == 2 && !s.centeredRoute && s.search && !s.search->offset && !branch.cp &&
        s.tick >= branch.boundary-11 && s.tick <= branch.boundary-8 && s.tick > f.cpTick+24) {
        // Snapshot only with all buttons released. The trace to the first
        // possible changed input must be reproduced on every subsequent run.
        bool down[2][4]{};
        for (size_t i=0; i<s.next && i<s.queue.size(); ++i) {
            auto const& q = s.queue[i];
            if (q.button>=1 && q.button<=3) down[q.p1?0:1][q.button]=q.down;
        }
        for (auto& player : down) for (bool held : player) if (held) return;
        branch.cp = pl->createCheckpoint();
        branch.tick = s.tick;
        branch.state[0] = tc::PlayerState::of(pl->m_player1);
        branch.state[1] = tc::PlayerState::of(pl->m_player2);
    }
    if (s.phase == 0 && !f.checking && !f.pending && s.search && s.search->offset == 0) {
        int t = f.target;
        if (t > f.cpTick + 24 && s.tick >= t &&
            s.tick < static_cast<int>(s.macro.inputs[s.index].time)-measureLimit()) {
            f.pending = pl->createCheckpoint();
            f.pendingTick = s.tick;
            f.pendingState[0] = tc::PlayerState::of(pl->m_player1);
            f.pendingState[1] = tc::PlayerState::of(pl->m_player2);
        }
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
    f.bad = false;
    return true;
}

// fin de la pasada de comprobacion: si no repite igual, se descarta
void fastVerify(bool died) {
    f.checking = false;
    bool ok = !died && !f.bad;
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
    auto& branch = f.branch;
    if (s.phase != 2 || s.centeredRoute || s.search->offset == 0 || s.retryRoute) {
        branch.cp = nullptr;
        branch.prefix.clear();
        branch.replay = false;
        if (s.phase == 2)
            branch.boundary = static_cast<int>(s.macro.inputs[s.follow].time + double(s.search->lo)/s.div);
    }
    s.retryRoute = false;
    if (s.phase == 0 && f.checkpoints && !f.checking && s.search && s.search->offset == 0)
        f.target = wanted();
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
    if (s.phase == 2 && s.search->offset && branch.cp && int(branch.prefix.size()) != branch.boundary-branch.tick) branch.cp=nullptr;
    if (s.phase == 2 && !s.centeredRoute && branch.cp && s.search->offset &&
        int(branch.prefix.size()) == branch.boundary - branch.tick && branch.prefix.size() >= 8) {
        chosen = branch.cp;
        branch.replay = true;
        use = true;
        tick = branch.tick;
        snapshot = branch.state;
    }
    s.loadedCheckpoint = nullptr;
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        pl->m_checkpointArray->addObject(chosen);
    }
    restart();
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        if (s.loadedCheckpoint != chosen) {
            s.resetting = true;
            pl->loadFromCheckpoint(chosen);
            s.resetting = false;
        }
        if (snapshot[0].sameMode(pl->m_player1)) snapshot[0].applyTo(pl->m_player1);
        if (snapshot[1].sameMode(pl->m_player2)) snapshot[1].applyTo(pl->m_player2);
        s.tick = tick;
        s.next = std::lower_bound(s.queue.begin(), s.queue.end(), tick + 1,
            [](Input const& in, int tick) { return in.time < tick; }) - s.queue.begin();
    }
}

} // namespace afw
