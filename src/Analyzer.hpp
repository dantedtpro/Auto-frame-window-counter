#pragma once
#include <algorithm>
#include <set>
#include <vector>

// Logica pura (sin Geode): decide que desplazamiento probar y junta el resultado.
// Unidad: sub-pasos de 1/div de frame. 0 = input original.
namespace afw {

enum class Precision { Fast, Normal, Max, Deep };

struct Search {
    int lo, hi;   // limites por los inputs vecinos (incluidos)
    int cap;      // ventana maxima en sub-pasos
    Precision mode;

    int offset = 0;          // prueba pendiente
    bool done = false, desync = false, capped = false, split = false;
    std::set<int> ok;

    int side = 0, dir = -1, step = 1, good = 0, bad = 0;
    bool bisect = false;
    int misses = 0;

    Search(int lo, int hi, int cap, Precision mode) : lo(lo), hi(hi), cap(cap), mode(mode) {}

    // Old edges are hints. Never infer that untested interior points survive.
    int seed[2] = {0, 0};
    bool seeding = false;
    bool allowOffCenter = false;
    int testedEdge = 0;
    bool edgePassed = false;

    int count() const { return static_cast<int>(ok.size()); }

    void report(bool survived) {
        if (done) return;
        if (seeding) {
            seeding = false;
            testedEdge=offset;
            edgePassed=survived;
            return probe(dir);
        }
        if (survived) ok.insert(offset);
        if (offset == 0 && ok.empty() && !started && !allowOffCenter) { desync = done = true; return; }
        if (mode == Precision::Deep) {
            // The display cap never truncates either side of the scan.
            if (!started) { started=true; startSide(); }
            else probe(offset+dir);
            return;
        }
        if (count() > cap) {
            if (mode==Precision::Max && !ok.empty()) split=*ok.rbegin()-*ok.begin()+1!=count();
            capped = done = true;
            return;
        }
        if (!started) {
            started = true;
            startSide();
            return;
        }
        // Normal corta en el primer fallo; Max sigue hasta 3 seguidos (ventanas partidas)
        if (mode != Precision::Fast) {
            misses = survived ? 0 : misses + 1;
            if (misses < (mode == Precision::Max ? 3 : 1)) probe(offset + dir); else nextSide();
            return;
        }
        // Fast: duplicar el salto hasta fallar y despues biseccion
        if (survived) good = offset; else { bad = offset; bisect = true; }
        if (bisect) {
            if (std::abs(bad - good) <= 1) { fillTo(good); nextSide(); }
            else offset = (good + bad) / 2;
        } else {
            int limit = dir < 0 ? lo : hi;
            if (good == limit) { fillTo(good); nextSide(); return; }
            step *= 2;
            offset = dir < 0 ? std::max(lo, good - step) : std::min(hi, good + step);
        }
    }

private:
    bool started = false;

    void fillTo(int edge) {
        for (int o = 0; o != edge; o += dir) ok.insert(o);
        ok.insert(edge);
        if (count() > cap) capped = done = true;
    }
    void probe(int o) {
        if (o < lo || o > hi) return nextSide();
        offset=o;
        if(o==testedEdge && testedEdge!=0) report(edgePassed);
    }
    void startSide() {
        dir = side == 0 ? -1 : 1;
        step = 1; good = 0; bisect = false; misses = 0;
        testedEdge=0;
        int edge = std::clamp(dir * seed[side], lo, hi);
        // A speculative distant seed can add work beyond the stopping
        // point of a sequential scan. Only Deep must visit it anyway.
        if (mode == Precision::Deep && edge * dir > 1) {
            seeding = true;
            offset = edge;
        } else probe(dir);
    }
    void nextSide() {
        if (done) return;
        if (++side > 1) {
            done = true;
            capped = count()>cap;
            if (!ok.empty()) split = *ok.rbegin() - *ok.begin() + 1 != count();
        } else startSide();
    }
};

} // namespace afw
