#include "Session.hpp"
#include "ExactState.hpp"

using namespace geode::prelude;

// Arranque desde un checkpoint justo antes del click (solo modo juego), verificado contra una pasada completa.
namespace afw {
namespace {
struct Fast {
    struct Snap { CCPoint p1, p2; double v1 = 0, v2 = 0; bool u1 = false, u2 = false, set = false; };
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
    int t = static_cast<int>(in[s.index].time) - measureLimit() - 30;
    for (size_t i = s.index; i-- > 0;) {
        if (in[i].time > t || !in[i].down) continue;
        bool released = false;
        for (size_t k = i + 1; k < in.size() && in[k].time <= t; ++k)
            if (!in[k].down && in[k].p1 == in[i].p1 && in[k].button == in[i].button) released = true;
        if (!released) t = static_cast<int>(in[i].time) - 2;
        break;
    }
    return t;
}
} // namespace

void fastClear() {
    f = {};
    f.checkpoints = PlayLayer::get() && Mod::get()->getSettingValue<bool>("checkpoints");
    f.rejoin = Mod::get()->getSettingValue<bool>("rejoin");
}
bool fastChecking() { return f.checking; }

// cada frame de fisica: guarda la referencia, verifica el checkpoint o detecta que volvio al recorrido original
void fastTick() {
    auto& s = state();
    auto layer = activeLayer();
    if (!layer || s.dead || s.mode != Mode::Analyze || !layer->m_player1 || !layer->m_player2) return;
    auto a = layer->m_player1;
    auto b = layer->m_player2;
    Fast::Snap now{a->getPosition(), b->getPosition(), a->m_yVelocity, b->m_yVelocity,
        a->m_isUpsideDown, b->m_isUpsideDown, true};
    size_t t = static_cast<size_t>(s.tick);
    if (s.phase == 5) {
        if (f.ref.size() <= t) f.ref.resize(t + 1);
        f.ref[t] = now;
        return;
    }
    bool match = false;
    if (t < f.ref.size() && f.ref[t].set) {
        auto const& r = f.ref[t];
        match = ccpDistance(now.p1, r.p1) < 0.001f && ccpDistance(now.p2, r.p2) < 0.001f &&
            std::abs(now.v1 - r.v1) < 0.001 && std::abs(now.v2 - r.v2) < 0.001 && now.u1 == r.u1 && now.u2 == r.u2;
    }
    if (f.checking) { if (!match) f.bad = true; return; }
    if ((s.phase == 1 || s.phase == 8) && s.tick <= s.trialEnd) {
        bool known = t < f.ref.size() && f.ref[t].set;
        if (s.phase == 1 && known && s.tick > static_cast<int>(s.macro.inputs[s.index].time))
            s.buffer.omitted(s.tick, match);
        if (s.phase == 8) {
            s.buffer.held(s.tick, match);
            // An immediate change is just another timed input. Allow a
            // delayed response to finish the trial before classifying it.
            if (!s.buffer.joining && !s.buffer.consistent && !s.buffer.delayed()) s.converged = true;
        }
    }
    if ((s.phase > 2 && s.phase != 7 && s.phase != 8) || !f.rejoin || s.tick <= s.settle + 2) { f.same = 0; return; }
    f.same = match ? f.same + 1 : 0;
    if (f.same >= 12) s.converged = true;
}

// despues de cada update: toma el checkpoint
void fastStep() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if (!f.checkpoints || !pl || s.dead || f.ref.empty()) return;
    if (s.phase == 0 && !f.checking && !f.pending && s.search && s.search->offset == 0) {
        int t = f.target;
        if (t > f.cpTick + 60 && s.tick >= t) {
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
    if (s.phase == 0 && f.checkpoints && !f.checking && s.search && s.search->offset == 0)
        f.target = wanted();
    // The held press may start before the current checkpoint. Use only
    // an earlier verified snapshot, never one after the removed release.
    bool previous = s.phase == 8 && f.cpTick >= static_cast<int>(s.buffer.start) &&
        f.prev && f.prevTick < static_cast<int>(s.buffer.start);
    int tick = previous ? f.prevTick : f.cpTick;
    auto* snapshot = previous ? f.prevState : f.state;
    bool use = f.checkpoints && pl && f.cp && (s.phase < 3 ||
        (s.phase == 8 && tick < static_cast<int>(s.buffer.start)) ||
        (s.phase == 7 && tick < s.probes[s.probeAt].press));
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        pl->m_checkpointArray->addObject(previous ? f.prev : f.cp);
    }
    restart();
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        if (snapshot[0].sameMode(pl->m_player1)) snapshot[0].applyTo(pl->m_player1);
        if (snapshot[1].sameMode(pl->m_player2)) snapshot[1].applyTo(pl->m_player2);
        s.tick = tick;
        s.next = std::lower_bound(s.queue.begin(), s.queue.end(), tick + 1,
            [](Input const& in, int tick) { return in.time < tick; }) - s.queue.begin();
    }
}

} // namespace afw
