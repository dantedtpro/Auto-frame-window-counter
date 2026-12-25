#pragma once
#include <cmath>
#include <limits>
#include <vector>

// Formula de NaN GD (nandl.pages.dev): precision L* para completar en un tiempo esperado.
namespace afw {

struct Timing { double seconds; double frames; };

struct Model { double respawn = 1, target = 86400, nerve = 0, fatigue = 0; };

inline double expectedTime(std::vector<Timing> const& list, double L, Model const& m) {
    double reach = 1, failTime = 0, last = 0;
    int i = 0;
    for (auto const& x : list) {
        ++i;
        double t = x.seconds + m.respawn;
        double s = 0.5 * (x.frames / 240.0) * L * std::exp(-m.nerve * x.seconds - m.fatigue * i);
        double p = std::erf(s / std::sqrt(2.0));
        failTime += t * reach * (1 - p);
        reach *= p;
        last = t;
    }
    if (reach <= 0) return std::numeric_limits<double>::infinity();
    return (last * reach + failTime) / reach;
}

inline double precision(std::vector<Timing> const& list, Model const& m = {}) {
    if (list.empty()) return 0;
    double lo = 0, hi = 1;
    while (expectedTime(list, hi, m) > m.target && hi < 1e9) hi *= 2;
    if (hi >= 1e9) return 0; // no se puede alcanzar (revisar nervios/fatiga)
    for (int k = 0; k < 100; ++k) {
        double mid = (lo + hi) / 2;
        (expectedTime(list, mid, m) > m.target ? lo : hi) = mid;
    }
    return hi;
}

} // namespace afw
