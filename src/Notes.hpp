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
    auto width=[&](int i){return parts[i].second-parts[i].first+1;};
    if(width(0)==width(1))
        return "Two equal windows of ("+num(double(width(0))/div)+")\n"+
            num(double(parts[1].first-parts[0].second-1)/div)+" frames apart at the edges";
    if(parts[1].first<=0)
        return "An earlier window of ("+num(double(width(0))/div)+")\n"+
            "opens before this one ("+num(double(width(1))/div)+")";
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
    int a=0,b=0,changes=0,turns=0,dir=0;
    double prev=samples.front();
    for (double x:samples) {
        if (!std::isfinite(x)) return {};
        a+=x==*low;
        b+=x==*high;
        int step=(x>prev)-(x<prev);
        if(step) {
            ++changes;
            if(dir && step!=dir) ++turns;
            dir=step;
        }
        prev=x;
    }
    if(a<2 || b<2 || changes<3) return {};
    auto range="("+num(*low)+") to ("+num(*high)+")";
    if(a+b==int(samples.size()) && changes==int(samples.size())-1)
        return "Either ("+num(*low)+") or ("+num(*high)+")\non alternating previous-click offsets";
    if(a+b==int(samples.size()) && b>a)
        return "Usually ("+num(*high)+") in these samples\nDrops to ("+num(*low)+") at some offsets";
    if(a+b==int(samples.size()))
        return "Either ("+num(*low)+") or ("+num(*high)+")\ndepending on the previous click";
    if(turns>=3 && samples.front()==*high && samples.back()==*high)
        return "Starts and ends at ("+num(*high)+")\nDips to ("+num(*low)+") in between";
    if(turns>=3) return "Fluctuates from "+range+"\nas the previous click shifts";
    return {};
}

// Only compare fresh searches with the same preceding press and resolution.
inline std::string repeatNote(int first,int second,int third,int div,int cap) {
    int lo=std::min({first,second,third}),hi=std::max({first,second,third});
    if(div<1 || lo<=0 || hi>=cap || hi-lo<.2*div || hi-lo>1.25*div) return {};
    if(first!=third && (first==second || second==third)) {
        int repeated=first==second?first:third;
        return "Two trials gave ("+num(double(repeated)/div)+")\nThe other gave ("+
            num(double(first==second?third:first)/div)+") at the same timing";
    }
    if(first!=second && second!=third && first!=third)
        return "Three runs at the same timing\n("+num(double(first)/div)+"), ("+
            num(double(second)/div)+"), ("+num(double(third)/div)+")";
    return "Same timing, different windows\n("+num(double(lo)/div)+") to ("+num(double(hi)/div)+") in 3 trials";
}

} // namespace afw
