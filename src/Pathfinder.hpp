#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstddef>
#include <set>
#include <vector>

namespace afw::route {
using Events=std::vector<int>; // alternating jump edges, in 240 Hz ticks
using Clock=std::chrono::steady_clock;
constexpr int minEdge=12, minPress=32;

inline bool human(Events const& e) {
    if(e.size()>20000) return false;
    int repeated=0, cadence=0;
    for(std::size_t i=0;i<e.size();++i) {
        if(e[i]<1 || (i && e[i]-e[i-1]<minEdge)) return false;
        if(i>=2 && i%2==0 && e[i]-e[i-2]<minPress) return false;
        if(i>=4 && e[i]-e[i-2]==e[i-2]-e[i-4]) ++repeated;
        else repeated=0;
        if(i>=4 && i%2==0) {
            int diff=(e[i]-e[i-2])-(e[i-2]-e[i-4]);
            cadence=std::abs(diff)<=1 ? cadence+1 : 0;
        }
        if(repeated>=6 || cadence>=4) return false;
    }
    return true;
}

// Measured advances after the initial seed. A plateau has no finite ETA.
struct Trend {
    struct Point {double seconds, fraction;};
    std::deque<Point> points;
    void observe(double seconds,double fraction) {
        if (!points.empty() && fraction<points.back().fraction+.001) return;
        points.push_back({seconds,fraction});
        while(points.size()>1 && seconds-points.front().seconds>45.) points.pop_front();
    }
    bool stalled(double now) const {
        return now-(points.empty() ? 0. : points.back().seconds)>=12.;
    }
    double estimate(double now) const {
        if(points.size()<3 || stalled(now)) return 0.;
        double gain=points.back().fraction-points.front().fraction;
        double dt=points.back().seconds-points.front().seconds;
        if(dt<4. || gain<.005) return 0.;
        return dt*(1.-points.back().fraction)/gain;
    }
};

struct Flight {
    int start=-1;
    float lo=0,hi=0;
    bool flat(int tick,float y,bool ship) {
        if(!ship) { start=-1; return false; }
        if(start<0) {start=tick; lo=hi=y;}
        lo=std::min(lo,y); hi=std::max(hi,y);
        if(hi-lo>1.f) {start=tick;lo=hi=y;}
        return tick-start>=96;
    }
};

struct Node {
    Events edges;
    int death=0, cursor=0, margin=0;
    bool airborne=false;
    int stagnant=0;
    double score() const {
        return death + margin*6. - cursor*1.5 - stagnant*27. - .75*edges.size();
    }
};

// Expand near a failed collision, keeping alternative prefixes for backtracking.
// Adjacent offsets probe timing tolerance using the same GD simulation.
struct Planner {
    std::vector<Node> beam;
    std::set<Events> visited;
    std::size_t stored=0;
    Events current, center;
    int parentTick=0, edit=-1, check=0, target=0, margin=0;
    bool flying=false;
    int trials=0, parentDepth=0, parentCursor=0;
    static constexpr int width=28;
    bool accept(Events e) {
        if(!human(e) || !visited.insert(e).second) return false;
        stored+=e.size()+1;
        if(stored>1500000 || visited.size()>50000) {
            visited.clear(); visited.insert(e); stored=e.size()+1;
        }
        current=std::move(e);
        return true;
    }
    void push(Events e,int tick,bool air,int safety,int stagnant=0) {
        if(tick<2) return;
        while(!e.empty() && e.back()>=tick) e.pop_back();
        if(std::any_of(beam.begin(),beam.end(),[&](auto const& n){return n.edges==e && n.death==tick;})) return;
        // Do not let variants dying on the same obstacle evict the whole frontier.
        if(stagnant && std::count_if(beam.begin(),beam.end(),[&](auto const& n){
            return n.stagnant && std::abs(n.death-tick)<=3;
        })>=4) return;
        beam.push_back({std::move(e),tick,0,safety,air,stagnant});
        if(beam.size()>width) beam.erase(std::min_element(beam.begin(),beam.end(),
            [](auto const& a,auto const& b){return a.score()<b.score();}));
    }
    bool next() {
        static constexpr int ground[]={30,44,18,56,10,68,24,36,5,80,14,50,96,62,21,115};
        static constexpr int flight[]={18,28,12,40,54,8,22,33,48,65,4,80,15,36,60,100};
        static constexpr int fine[]={-4,4,-9,9,-16,16,-25,25,-1,1,-2,2,-6,6,-12,12};
        while(!beam.empty()) {
            auto it=std::max_element(beam.begin(),beam.end(),
                [](auto const& a,auto const& b){return a.score()<b.score();});
            if(it->cursor>= (it->stagnant ? 80 : 464)) {beam.erase(it); continue;}
            int k=it->cursor++;
            parentCursor=k;
            auto e=it->edges;
            parentTick=it->death;
            parentDepth=it->stagnant;
            if(k>=80) {
                // Sweep all missing one-tick offsets. Replace the tail rather
                // than stacking another correction on the same failed jump.
                int lead=1+(((k-80)/2)*37)%192;
                int at=parentTick-lead;
                if(at<1) continue;
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                if(edit%2==0 && k%2==0) e.push_back(at+14+(lead*7)%23);
            } else if(k%3==1 && !e.empty()) {
                // Move the preceding edge, or its complete press/release pair.
                int j=int(e.size())-1;
                if(k>=49 && j%2==1) --j;
                int delta=fine[(k/3)%16];
                for(int i=j;i<int(e.size());++i) e[i]+=delta;
                edit=j;
            } else {
                int lead=(it->airborne?flight:ground)[(k/3)%16];
                if(k>=48) lead=1+(k-48)*3;
                int at=std::max(1,parentTick-lead);
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                if(edit%2==0 && k%3!=2)
                    e.push_back(at+12+(at+int(e.size())*7+k*11)%25);
            }
            if(e[edit]>=parentTick || !accept(std::move(e))) continue;
            return true;
        }
        return false;
    }
    void failed(int tick,bool air) {
        if(edit<0 || tick<parentTick+36 || current.empty()) {
            int depth=(edit<0 || tick>=parentTick+8) ? 0 : parentDepth+1;
            if((!depth || (depth<=2 && parentCursor<24)) && (edit<0 || tick>=parentTick-8))
                push(current,tick,air,0,depth);
            return;
        }
        center=current;
        target=tick;
        flying=air;
        check=1; margin=0;
    }
    bool probe() {
        while(check && check<=2) {
            auto e=center;
            int delta=check==1?-3:3;
            e[edit]+=delta;
            if(edit%2==0 && edit+1<int(e.size())) e[edit+1]+=delta;
            if(human(e)) {current=std::move(e);return true;}
            ++check;
        }
        if(check) {
            push(center,target,flying,margin);
            check=0;
        }
        return false;
    }
    int horizon() const {return std::min(parentTick+72,target-1);}
    void observed(bool safe) {margin+=safe; ++check;}
};
}
