#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

// Formula de NaN GD (nandl.pages.dev): precision L* para completar en un tiempo esperado.
namespace afw {

struct Timing { double seconds; double frames; };

struct Model { double respawn = 1, target = 86400, nerve = 0, fatigue = 0; bool linked = false; };

// L* encadenada: el error de timing se arrastra al click siguiente y se olvida en ~1/4 s.
// Devuelve P(acertar) condicional a haber acertado los anteriores.
struct Chain {
    static constexpr int N = 24;
    double z[N] = {}, f[N] = {}, width = 0, lastTime = 0;
    bool first = true;
    double step(double s, double time) {
        double rho = first ? 0 : std::min(0.95, std::exp(-std::max(0.0, time - lastTime) / 0.25));
        double sd = std::sqrt(1 - rho * rho), w = 2 * s / N, next[N], pos[N], mass = 0;
        for (int i = 0; i < N; ++i) {
            pos[i] = -s + (i + 0.5) * w;
            double v = 0;
            if (first) v = std::exp(-0.5 * pos[i] * pos[i]) / 2.5066282746;
            else for (int j = 0; j < N; ++j) {
                double d = (pos[i] - rho * z[j]) / sd;
                v += f[j] * width * std::exp(-0.5 * d * d) / (2.5066282746 * sd);
            }
            next[i] = v;
            mass += v * w;
        }
        for (int i = 0; i < N; ++i) { z[i] = pos[i]; f[i] = mass > 0 ? next[i] / mass : 0; }
        width = w; lastTime = time; first = false;
        return std::min(1.0, mass);
    }
};

inline double expectedTime(std::vector<Timing> const& list, double L, Model const& m) {
    double reach = 1, failTime = 0, last = 0;
    int i = 0;
    Chain chain;
    for (auto const& x : list) {
        ++i;
        double t = x.seconds + m.respawn;
        double s = 0.5 * (x.frames / 240.0) * L * std::exp(-m.nerve * x.seconds - m.fatigue * i);
        double p = m.linked ? chain.step(s, x.seconds) : std::erf(s / std::sqrt(2.0));
        failTime += t * reach * (1 - p);
        reach *= p;
        if (reach==0) return std::numeric_limits<double>::infinity();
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
        if(mid==lo || mid==hi) break;
        (expectedTime(list, mid, m) > m.target ? lo : hi) = mid;
    }
    return hi;
}

} // namespace afw
