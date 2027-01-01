#pragma once
#include "Probability.hpp"
#include <map>
#include <tuple>

namespace afw::skill {
enum Evidence { Outside, Omitted, Inside, Unknown };
struct Hotspot {
    Impact example;
    int hits=0;
    std::array<int,4> causes{};
    bool historical=false;
};
struct Forecast {
    int attempts=0,unlinked=0;
    bool legacy=false;
    std::vector<Hotspot> spots;
};
// Count one terminal outcome per attempt. An AFW2 tick has no collision
// identity or reliable denominator, even if a later run dies at that tick.
inline Forecast forecast(std::vector<Edge> const& edges,Outcomes const& log,
                         std::atomic<bool> const& cancel) {
    Forecast result;
    result.legacy=log.legacy;
    result.attempts=int(log.recent.size());
    std::map<Id,Impact> deaths;
    for(auto& x:log.recent)if(x.died)deaths.emplace(x.attempt,x);
    auto older=log.older;
    // Prefer native outcomes over imported observations for the same ID.
    std::map<Id,int> linked;
    for(auto& e:edges) {
        if(cancel.load())return {};
        for(auto& a:e.data.samples)if(a.death>0 && deaths.contains(a.attempt) &&
           deaths.at(a.attempt).tick==a.death)linked[a.attempt]=a.death;
        for(auto& a:e.data.samples)if(a.death>0 && !deaths.contains(a.attempt) &&
            (log.recent.empty() || a.attempt>=log.recent.front().attempt)) {
            older[a.attempt]=a.death;
            if(older.size()>48)older.erase(older.begin());
        }
    }
    for(auto const& hit:log.recent) older.erase(hit.attempt);
    result.unlinked=int(deaths.size()-linked.size());
    result.legacy|=!older.empty();
    for(auto [id,tick]:older)if(!deaths.contains(id)) {
        Impact hit;hit.attempt=id;hit.died=true;hit.tick=tick;
        deaths.emplace(id,hit);
    }
    std::map<std::tuple<bool,int,int,int,int>,Hotspot> buckets;
    for(auto& [id,x]:deaths) {
        if(cancel.load())return {};
        bool historical=older.contains(id);
        int segment=x.slot<0?x.tick/240:0;
        auto& b=buckets[{historical,x.player,x.slot,x.type,segment}];
        b.example=x;b.historical=historical;++b.hits;
        Cursor lanes[6];
        Evidence evidence=Unknown;
        double latest=-1;
        unsigned players=0;
        // Evaluate real samples using the same conditional masks as Train
        // Odds. Only interpret the last half-second on the affected lane.
        for(auto& e:edges) {
            if(e.lane<0 || e.lane>=6 || (x.player && !e.shared && 1+e.lane/3!=x.player))continue;
            if(e.time>x.tick+24)break;
            auto& v=e.data.samples;
            auto it=std::lower_bound(v.begin(),v.end(),id,[](auto& a,Id i){return a.attempt<i;});
            if(it==v.end() || it->attempt!=id || !e.valid || e.data.main.ok.empty()) {
                lanes[e.lane]={};
                if(e.time<=x.tick && e.time>=latest){latest=e.time;evidence=Unknown;}
                continue;
            }
            double at=e.time+it->delta;
            if(at>x.tick)continue;
            if(at>=x.tick-120)players|=1u<<(e.lane/3);
            bool hit=lanes[e.lane].accept(e.data,e.time,e.down,*it);
            if(at>=latest && at>=x.tick-120) {
                latest=at;
                evidence=it->missed?Omitted:hit?Inside:Outside;
            }
        }
        if(!x.player && players==3)evidence=Unknown;
        ++b.causes[evidence];
    }
    for(auto& [key,b]:buckets)result.spots.push_back(b);
    std::stable_sort(result.spots.begin(),result.spots.end(),[](auto& a,auto& b){
        return a.historical!=b.historical?!a.historical:a.hits>b.hits;
    });
    return result;
}
}
