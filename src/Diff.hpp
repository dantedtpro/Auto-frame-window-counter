#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

// Que cambio en el nivel y desde que X (logica pura)
namespace afw {
struct Obj {
    uint64_t hash; float x; int id;
    bool operator<(Obj const& o) const { return hash < o.hash; }
};
struct Change { bool any = false; float x = 0; int id = 0; };

inline Change diff(std::vector<Obj> const& a, std::vector<Obj> const& b) { // ambos ordenados
    std::vector<Obj> d;
    std::set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(d));
    if (d.empty()) return {};
    auto first = std::min_element(d.begin(), d.end(), [](Obj const& l, Obj const& r) { return l.x < r.x; });
    return {true, first->x, first->id};
}
// sin CBF los inputs caen cada 240/fps frames: fraccion de fases en las que la ventana es alcanzable
inline double fpsChance(double window, double fps) { return std::min(1.0, window * fps / 240.0); }
}
