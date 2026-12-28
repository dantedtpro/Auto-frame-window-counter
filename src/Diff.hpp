#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

// Que cambio en el nivel y desde que X (logica pura)
namespace afw {
struct Obj {
    uint64_t hash; float x; int id; float y=0, radius=15;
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
// Find the input that controls the sampled route at the changed obstacle.
// Reject remote edits instead of assigning them to the first or last click.
template<class Results, class Route>
size_t affected(Obj o, Results const& results, Route const& route) {
    size_t pick=results.size();
    float best=1e30f;
    double tick=-1;
    for(size_t t=1;t<route.size();++t) {
        auto const& a=route[t];
        if(a.x<=0 || a.max<a.min) continue;
        float dx=std::abs(a.x-o.x), dy=std::max({0.f,a.min-o.y,o.y-a.max});
        float reach=o.radius+a.half+12.f;
        if(dx>reach || dy>reach) continue;
        float d=dx*dx+dy*dy;
        if(d<best) {best=d; tick=double(t);}
    }
    double last=-1;
    for(size_t i=0;i<results.size();++i) {
        auto const& r=results[i];
        if((!r.down && r.mode!=1 && r.mode!=4 && r.mode!=5 && r.mode!=7)) continue;
        if(tick>=0 && r.p1) {
            if(r.time<=tick && r.time>last) {pick=i; last=r.time;}
            continue;
        }
        if(!route.empty() && r.p1) continue;
        float dx=o.x-r.x,dy=std::abs(o.y-r.y);
        if(dx<0 || dx>240+o.radius || dy>120+o.radius) continue;
        float d=dx*dx+dy*dy;
        if(d<best) {best=d;pick=i;}
    }
    return pick;
}
// sin CBF los inputs caen cada 240/fps frames: fraccion de fases en las que la ventana es alcanzable
inline double fpsChance(double window, double fps) { return std::min(1.0, window * fps / 240.0); }
}
