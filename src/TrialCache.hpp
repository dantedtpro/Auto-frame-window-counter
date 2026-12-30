#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <unordered_map>
#include <functional>
#include <compare>
#include <utility>
#include <vector>

namespace afw::trial {
// Index + exact time before the stable sort uniquely specifies each change.
// Only timing trials are eligible. Never share across levels or analyses.
struct Key {
    int end = 0;
    double settle = 0;
    std::array<std::pair<std::size_t,double>,4> edits{};
    bool offCenter=false;
    auto operator<=>(Key const&) const = default;
};
// Hash the exact trial under one immutable macro and settings snapshot.
// Full Key equality is still mandatory on collisions.
struct KeyHash {
    std::size_t operator()(Key const& k) const noexcept {
        std::size_t h=std::hash<double>{}(k.settle);
        auto mix=[&](std::size_t v){h^=v+0x9e3779b9u+(h<<6)+(h>>2);};
        mix(k.end); mix(k.offCenter);
        for(auto const& [index,time]:k.edits) {
            if(!index) break;
            mix(index); mix(std::hash<double>{}(time));
        }
        return h;
    }
};
struct Outcome { int death, tick; bool converged=false; };
struct Cache {
    std::unordered_map<Key,Outcome,KeyHash> results;
    Key key;
    bool eligible = false, hit = false;
    std::size_t lo = 0, hi = 0;
    bool reusable = false;
    template<class Inputs>
    void begin(Inputs const& original, Inputs& work, bool timing) {
        if (timing && reusable && original.size()==work.size() && hi<=work.size()) {
            if (lo<hi) std::copy(original.begin()+lo,original.begin()+hi,work.begin()+lo);
        } else work=original;
        reusable=timing;
        lo=original.size();
        hi=0;
        hit=eligible=false;
    }
    void touch(std::size_t i) {lo=std::min(lo,i); hi=std::max(hi,i+1);}
    template<class Inputs>
    double finish(Inputs const& original, Inputs& work, double base, int end, bool allow) {
        key={};
        key.end=end;
        key.settle=base;
        std::size_t n=0;
        for (auto i=lo; i<hi; ++i) {
            if (original[i].time==work[i].time) continue;
            key.settle=std::max({key.settle, original[i].time, work[i].time});
            if(n<key.edits.size()) key.edits[n]={i+1,work[i].time};
            ++n;
        }
        eligible=allow && n && n<=key.edits.size();
        if (n) {
            double low=work[lo].time, high=low;
            for(auto i=lo;i<hi;++i) {
                low=std::min(low,work[i].time); high=std::max(high,work[i].time);
            }
            while(lo && work[lo-1].time>low) --lo;
            while(hi<work.size() && work[hi].time<high) ++hi;
            auto before=[](auto const& a, auto const& b){return a.time<b.time;};
            if(!std::is_sorted(work.begin()+lo,work.begin()+hi,before))
                std::stable_sort(work.begin()+lo,work.begin()+hi,before);
        }
        return key.settle;
    }
    bool lookup(Outcome& out) {
        if(!eligible) return false;
        auto it=results.find(key);
        if(it==results.end()) return false;
        out=it->second;
        return hit=true;
    }
    void remember(Outcome out) {
        if(!eligible || hit) return;
        if(results.size()>=8192) results.clear();
        results.emplace(key,out);
    }
};
}
