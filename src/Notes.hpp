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

struct Fact {
    double window, early, late, shift = 0, gain = 0, move = 0, chainLo = -1, chainHi = -1, time = 0;
    bool down = true, extra = false;
};

// una aclaracion corta por click (o ninguna); los () se pintan con el color de su rango
inline std::vector<std::string> extraNotes(std::vector<Fact> const& list) {
    std::vector<std::string> out(list.size());
    size_t best = list.size(), presses = 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].down) { ++presses; if (best == list.size() || list[i].window < list[best].window) best = i; }
    size_t streakEnd = 0, spamEnd = 0;
    double previous = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        auto const& f = list[i];
        auto& t = out[i];
        if (f.shift != 0) t = "Moved " + num(std::abs(f.shift)) + "f " + (f.shift > 0 ? "later" : "earlier") + " to survive";
        if (!f.down) continue;
        size_t run = i, burst = i;
        while (run < list.size() && (!list[run].down || list[run].window <= 1)) ++run;
        int perfects = 0, clicks = 0;
        for (size_t k = i; k < run; ++k) perfects += list[k].down;
        for (; burst < list.size() && list[burst].time - f.time <= 60; ++burst) clicks += list[burst].down;
        bool wasPerfect = previous > 0 && previous <= 1;
        if (!t.empty()) {}
        else if (f.extra) t = "This click is not needed";
        else if (i == best && presses > 3) t = "Tightest click of the level: (" + num(f.window) + ")";
        else if (perfects >= 3 && i >= streakEnd && !wasPerfect) { t = std::to_string(perfects) + " frame perfects in a row"; streakEnd = run; }
        else if (clicks >= 5 && i >= spamEnd) { t = "Spam: " + std::to_string(clicks) + " clicks in a quarter second"; spamEnd = burst; }
        else if (f.gain > 0) t = "Click " + num(std::abs(f.move)) + "f " + (f.move > 0 ? "later" : "earlier") + " and the next one grows by " + num(f.gain) + "f";
        else if (f.chainLo >= 0 && f.chainHi - f.chainLo >= 1) t = "Next click varies between (" + num(f.chainLo) + ") and (" + num(f.chainHi) + ")";
        else if (previous >= 4 && f.window * 3 <= previous) t = "Window drops from (" + num(previous) + ") to (" + num(f.window) + ")";
        else if (f.early >= 6 && f.late <= 1) t = "Buffer friendly: " + num(f.early) + "f early, only " + num(f.late) + "f late";
        else if (f.late == 0 && f.early >= 1) t = "No room to be late";
        else if (f.early == 0 && f.late >= 1) t = "No room to be early";
        else if (f.window <= 1) t = "Frame perfect";
        previous = f.window;
    }
    return out;
}

} // namespace afw
