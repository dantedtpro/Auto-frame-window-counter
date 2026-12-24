#include "Session.hpp"

using namespace geode::prelude;

// Arranque desde un checkpoint justo antes del click (solo modo juego), verificado contra una pasada completa.
namespace afw {
namespace {
struct Fast {
    std::vector<CCPoint> ref;          // posicion del jugador por frame, pasada completa
    Ref<CheckpointObject> cp, pending;
    int cpTick = 0, pendingTick = 0;
    bool checking = false, bad = false;
} f;

bool enabled() {
    return PlayLayer::get() && Mod::get()->getSettingValue<bool>("fast-start");
}

// frame donde conviene guardar: antes del rango de prueba y sin botones apretados
int wanted() {
    auto& s = state();
    auto const& in = s.macro.inputs;
    int t = static_cast<int>(in[s.index].time) - static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-window")) - 30;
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

void fastClear() { f = {}; }
bool fastChecking() { return f.checking; }

// cada frame de fisica: guarda la referencia o compara contra ella
void fastTick() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if (!pl || s.dead || (s.phase != 5 && !f.checking)) return;
    auto pos = pl->m_player1->getPosition();
    size_t t = static_cast<size_t>(s.tick);
    if (s.phase == 5) {
        if (f.ref.size() <= t) f.ref.resize(t + 1, CCPoint{-1.f, -1.f});
        f.ref[t] = pos;
    } else if (t >= f.ref.size() || ccpDistance(pos, f.ref[t]) >= 0.01f) f.bad = true;
}

// despues de cada update: toma el checkpoint
void fastStep() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if (!enabled() || !pl || s.dead || f.ref.empty()) return;
    if (s.phase == 0 && !f.checking && !f.pending && s.search && s.search->offset == 0) {
        int t = wanted();
        if (t > f.cpTick + 60 && s.tick >= t) {
            f.pending = pl->createCheckpoint();
            f.pendingTick = s.tick;
        }
    }
}

// el nuevo checkpoint pasa a ser el actual, pero primero se comprueba
bool fastPromote() {
    if (!f.pending) return false;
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
    if (!ok) f.cp = nullptr; // vuelve a empezar desde el inicio
}

// reinicia desde el checkpoint si hay uno valido
void fastRestart() {
    auto& s = state();
    auto pl = PlayLayer::get();
    f.pending = nullptr;
    bool use = enabled() && pl && f.cp && s.phase < 3;
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        pl->m_checkpointArray->addObject(f.cp);
    }
    restart();
    if (use) {
        pl->m_checkpointArray->removeAllObjects();
        s.tick = f.cpTick;
        s.next = 0;
        while (s.next < s.queue.size() && static_cast<int>(s.queue[s.next].time) <= f.cpTick) ++s.next;
    }
}

} // namespace afw
