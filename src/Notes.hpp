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

// ventanas medidas con el click anterior en distintas posiciones de su ventana
inline std::string sampleNote(std::vector<double> const& samples) {
    if (samples.size() < 2) return "";
    std::map<long, int> groups; // en centesimas
    double sum = 0;
    for (double v : samples) { ++groups[std::lround(v * 100)]; sum += v; }
    double lo = groups.begin()->first / 100.0, hi = groups.rbegin()->first / 100.0;
    if (groups.size() < 2 || hi - lo < 0.2) return "";
    if (groups.size() <= 3) {
        std::string text;
        for (auto const& [v, n] : groups)
            text += "(" + num(v / 100.0) + ") " + num(std::round(100.0 * n / samples.size())) + "% of the time\n";
        return text + "Depends on previous click";
    }
    return "Depends on previous click.\nRanges from (" + num(lo) + ") to (" + num(hi) + "), average (" +
        num(sum / samples.size()) + ")";
}

} // namespace afw
