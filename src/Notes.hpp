#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

// Aclaraciones cortas (logica pura). Los numeros entre () se pintan con el color de su rango.
namespace afw {

inline std::string num(double v) {
    char b[24];
    std::snprintf(b, sizeof b, "%.3g", v);
    return b;
}

// ventana partida: ok = desplazamientos validos en sub-pasos de 1/div
inline std::string splitNote(std::set<int> const& ok, int div) {
    std::vector<std::pair<int, int>> parts;
    for (int o : ok)
        if (!parts.empty() && o == parts.back().second + 1) parts.back().second = o;
        else parts.push_back({o, o});
    if (parts.size() < 2) return "";
    std::string text = "There are " + std::to_string(parts.size()) + " disconnected windows";
    for (size_t i = 0; i < parts.size() && i < 3; ++i)
        text += std::string(i ? " and" : "\n") + " (" + num((parts[i].second - parts[i].first + 1.0) / div) + ")";
    return text + "\nseparated by " + num((parts[1].first - parts[0].second - 1.0) / div) + " frames";
}

// samples: la ventana de este click segun donde hiciste el anterior, de temprano a tarde.
// across: ancho de la ventana del click anterior.
inline std::string sampleNote(std::vector<double> const& samples, double across = 0) {
    if (samples.size() < 2) return "";
    std::map<long, int> groups; // en centesimas
    double sum = 0;
    for (double v : samples) { ++groups[std::lround(v * 100)]; sum += v; }
    double lo = groups.begin()->first / 100.0, hi = groups.rbegin()->first / 100.0;
    if (groups.size() < 2 || hi - lo < 0.2) return "";
    auto p = [&](double v) { return "(" + num(v) + ")"; };
    std::string over = across > 0 ? " across " + p(across) : "", avg = p(sum / samples.size());
    size_t n = samples.size();
    int turns = 0, last = 0;
    for (size_t i = 1; i < n; ++i) {
        double d = samples[i] - samples[i - 1];
        int dir = d > 0.01 ? 1 : d < -0.01 ? -1 : 0;
        if (dir && last && dir != last) ++turns;
        if (dir) last = dir;
    }
    if (groups.size() == 2) {
        long a = groups.begin()->first, b = groups.rbegin()->first;
        int na = groups[a], nb = groups[b];
        if (na == 1 || nb == 1) // uno solo distinto
            return "Usually " + p((na > nb ? a : b) / 100.0) + "\ncan also be " + p((na > nb ? b : a) / 100.0);
        if (turns >= 2) return "Either " + p(lo) + " or " + p(hi) + "\ndepending on the alignment";
        if (std::abs(na - nb) <= 1 && turns == 0)
            return (samples.front() < samples.back() ? "Rises after " : "Falls after ") + p(across / 2) +
                "\nfrom " + p(samples.front()) + " to " + p(samples.back());
    }
    if (groups.size() <= 3) {
        std::string text;
        for (auto const& [v, count] : groups)
            text += p(v / 100.0) + " " + num(std::round(100.0 * count / n)) + "% of the time\n";
        return text + "depending on the previous click";
    }
    if (turns == 0)
        return std::string("Depends on previous click.\n") + (samples.front() < samples.back() ? "Grows" : "Shrinks") +
            " from " + p(samples.front()) + " to " + p(samples.back()) + over;
    if (turns == 1) {
        bool peak = samples[1] >= samples[0] && samples[n - 1] <= samples[n - 2];
        return std::string(peak ? "Peaks at " + p(hi) : "Drops to " + p(lo)) + " in the middle\nof the previous window, " +
            (peak ? p(lo) : p(hi)) + " at the edges";
    }
    if (turns >= 3)
        return "Cycles from " + p(lo) + " to " + p(hi) + " in a\nsawtooth pattern" + over + "\nAverage is around " + avg;
    return "Fluctuates " + p(lo) + " to " + p(hi) + over + "\nAverage is around " + avg;
}

} // namespace afw
