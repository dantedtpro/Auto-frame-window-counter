#pragma once
#include <algorithm>
#include <cmath>

// Estadistica de TUS clicks (logica pura). Diferencias en frames contra el click medido.
namespace afw {

struct Habit {
    int n = 0;
    double sum = 0, sq = 0;
    void add(double d) { ++n; sum += d; sq += d * d; }
    double mean() const { return n ? sum / n : 0; }
    double sigma() const {
        double var = n > 1 ? (sq - sum * sum / n) / (n - 1) : 0;
        return std::sqrt(std::max(var, 0.0625)); // piso de 0.25 f
    }
    // probabilidad de caer en la ventana [-early-0.5, late+0.5]
    double chance(double early, double late) const {
        auto cdf = [this](double x) { return 0.5 * std::erfc((mean() - x) / (sigma() * std::sqrt(2.0))); };
        return cdf(late + 0.5) - cdf(-early - 0.5);
    }
};

// cuanto correr tu click para quedar en el centro de la ventana (+ = mas tarde)
inline double aim(double early, double late) { return (late - early) / 2; }

} // namespace afw

#include "Skill.hpp"
