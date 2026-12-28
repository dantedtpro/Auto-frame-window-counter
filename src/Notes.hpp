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
    if (div<1 || parts.size()!=2 || !ok.count(0)) return "";
    for (auto [a,b]:parts)
        if (b-a+1 < std::max(1,div/4)) return {};
    std::string text = "There are " + std::to_string(parts.size()) + " disconnected windows";
    for (size_t i = 0; i < parts.size() && i < 3; ++i)
        text += std::string(i ? " and" : "\n") + " (" + num((parts[i].second - parts[i].first + 1.0) / div) + ")";
    return text + "\nseparated by " + num((parts[1].first - parts[0].second - 1.0) / div) + " frames";
}

// Evidence comes from moving the previous press, not repeated random trials.
inline std::string sampleNote(std::vector<double> const& samples, double across = 0) {
    if (samples.size()<5 || across<=0) return {};
    auto [low,high]=std::minmax_element(samples.begin(),samples.end());
    if (*low<=0 || *high-*low<.2 || *high-*low>1.25) return {};
    int a=0,b=0,changes=0;
    double prev=samples.front();
    for (double x:samples) {
        if (!std::isfinite(x)) return {};
        if(x==*low) ++a;
        else if(x==*high) ++b;
        else return {};
        if(x!=prev) ++changes;
        prev=x;
    }
    if(a<2 || b<2 || changes<3) return {};
    return "Either ("+num(*low)+") or ("+num(*high)+")\ndepending on the previous click";
}

template<class Results>
void limitNotes(Results& results) {
    std::set<std::string> shown;
    std::vector<double> times;
    // Prefer disconnected windows. Reserve 12 seconds around each message.
    for(bool split:{true,false}) for(auto& r:results) {
        if(r.note.empty() || (r.tag=="*")!=split) continue;
        if(r.stale || !r.down || times.size()>=4 || shown.contains(r.note) ||
           std::any_of(times.begin(),times.end(),[&](double t){return std::abs(r.time-t)<12*240;})) {
            r.note.clear();
            continue;
        }
        shown.insert(r.note);
        times.push_back(r.time);
    }
}
} // namespace afw
