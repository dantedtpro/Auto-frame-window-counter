#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <unordered_map>
#include <vector>

namespace afw::gaps {
struct Box { float x, y, w, h; };
// Draw only the parts of a past hitbox outside the current player(s).
template<class Emit>
void outside(Box b, Box const* players, int count, Emit const& emit) {
    if (count == 0) { emit(b); return; }
    auto p = *players;
    float l = std::max(b.x,p.x), r = std::min(b.x+b.w,p.x+p.w);
    float d = std::max(b.y,p.y), u = std::min(b.y+b.h,p.y+p.h);
    if (r <= l || u <= d) return outside(b,players+1,count-1,emit);
    if (l > b.x) outside({b.x,b.y,l-b.x,b.h},players+1,count-1,emit);
    if (r < b.x+b.w) outside({r,b.y,b.x+b.w-r,b.h},players+1,count-1,emit);
    if (d > b.y) outside({l,b.y,r-l,d-b.y},players+1,count-1,emit);
    if (u < b.y+b.h) outside({l,u,r-l,b.y+b.h-u},players+1,count-1,emit);
}

struct Sample { Box box; int tick, player; };
struct Range { float low, high; };
struct Band { float x, end; Range l,r; };
// Split a sloping strip at all four sides of a hitbox, retaining its slope.
template<class Emit>
void clip(Band b, Box const* players, int count, Emit const& emit) {
    if (!count) {emit(b); return;}
    Box p=*players;
    if (b.end<=p.x || b.x>=p.x+p.w || std::max(b.l.high,b.r.high)<=p.y ||
        std::min(b.l.low,b.r.low)>=p.y+p.h) return clip(b,players+1,count-1,emit);
    float cuts[8]={b.x,b.end};
    int n=2;
    auto cut=[&](float x){if(x>b.x && x<b.end) cuts[n++]=x;};
    cut(p.x); cut(p.x+p.w);
    for(float y:{p.y,p.y+p.h}) {
        if(b.r.low!=b.l.low) cut(b.x+(b.end-b.x)*(y-b.l.low)/(b.r.low-b.l.low));
        if(b.r.high!=b.l.high) cut(b.x+(b.end-b.x)*(y-b.l.high)/(b.r.high-b.l.high));
    }
    std::sort(cuts,cuts+n);
    auto at=[&](float x){
        float t=(x-b.x)/(b.end-b.x);
        return Range{b.l.low+(b.r.low-b.l.low)*t,b.l.high+(b.r.high-b.l.high)*t};
    };
    for(int i=1;i<n;++i) {
        float x=cuts[i-1],end=cuts[i];
        if(x>=end) continue;
        auto l=at(x),r=at(end);
        auto push=[&](Range a,Range z){
            if(a.high>a.low || z.high>z.low) clip({x,end,a,z},players+1,count-1,emit);
        };
        if(end<=p.x || x>=p.x+p.w) {push(l,r);continue;}
        auto below=[&](Range v){return Range{v.low,std::clamp(p.y,v.low,v.high)};};
        auto above=[&](Range v){return Range{std::clamp(p.y+p.h,v.low,v.high),v.high};};
        push(below(l),below(r)); push(above(l),above(r));
    }
}
struct Span { int x; float low, high; int safe; };

// Keep disjoint routes separate. Each column samples the middle of one world unit.
struct Column {
    std::vector<Range> safe, failed;
    static void merge(std::vector<Range>& ranges, Range add) {
        if (!ranges.empty() && ranges.front().low<=add.low && ranges.front().high>=add.high) return;
        auto i = ranges.begin();
        while (i != ranges.end() && i->high < add.low) ++i;
        if (i == ranges.end() || i->low > add.high) {
            ranges.insert(i, add);
            return;
        }
        i->low = std::min(i->low, add.low);
        i->high = std::max(i->high, add.high);
        while (i + 1 != ranges.end() && (i + 1)->low <= i->high) {
            i->high = std::max(i->high, (i + 1)->high);
            ranges.erase(i + 1);
        }
    }
    void emit(int x, std::vector<Span>& out) const {
        for (auto r : safe) out.push_back({x, r.low, r.high, 1});
        for (auto r : failed) {
            for (auto s : safe) {
                if (s.high <= r.low) continue;
                if (s.low >= r.high) break;
                if (s.low > r.low) out.push_back({x, r.low, s.low, 0});
                r.low = std::max(r.low, s.high);
                if (r.low >= r.high) break;
            }
            if (r.low < r.high) out.push_back({x, r.low, r.high, 0});
        }
    }
};
// Convert samples at column centres into shared endpoints. Only join bands
// with an unambiguous neighbour. A portal or a fork keeps its vertical edge.
template<class Draw>
void contours(std::vector<Span>& spans, Draw draw) {
    std::sort(spans.begin(), spans.end(), [](Span a, Span b) {
        if (a.x != b.x) return a.x < b.x;
        return a.low < b.low;
    });
    for (std::size_t i = 0; i < spans.size(); ++i) {
        auto const& a = spans[i];
        auto side = [&](int direction) {
            Range edge{a.low, a.high};
            auto j = static_cast<std::ptrdiff_t>(i) + direction;
            for (; j >= 0 && static_cast<std::size_t>(j) < spans.size(); j += direction) {
                auto const& b = spans[j];
                if (b.x == a.x) continue;
                if (b.x != a.x + direction) break;
                if (a.safe != b.safe || a.high <= b.low || b.high <= a.low) continue;
                // Smooth each boundary independently at splits and merges.
                if (std::abs(a.low - b.low) <= 3.f) edge.low = (a.low + b.low) * .5f;
                if (std::abs(a.high - b.high) <= 3.f) edge.high = (a.high + b.high) * .5f;
            }
            if(edge.high<edge.low) return Range{a.low,a.high};
            return edge;
        };
        draw(a, side(-1), side(1));
    }
}

struct Map {
    static constexpr int page=128;
    std::unordered_map<int, std::array<Column,page>> columns;
    static int first(float x) {return static_cast<int>(std::ceil(x-.5f));}
    static bool valid(Box b) {
        return std::abs(b.x)<1e7f && std::abs(b.y)<1e7f &&
            b.w>0 && b.w<1000 && b.h>0 && b.h<1000;
    }
    void add(Box b,bool survived) {
        if (!valid(b)) return;
        int end=first(b.x+b.w);
        for(int x=first(b.x);x<end;) {
            int base=x & ~(page-1);
            auto& row=columns[base];
            int stop=std::min(base+page,end);
            for(;x<stop;++x) {
                auto& c=row[x-base];
                Column::merge(survived?c.safe:c.failed,{b.y,b.y+b.h});
            }
        }
    }
    void sweep(Sample a,Sample b,bool survived) {
        add(b.box,survived);
        auto u=a.box,v=b.box;
        if (b.tick!=a.tick+1 || a.player!=b.player || u.w!=v.w || u.h!=v.h ||
            !valid(v) || !valid(u) || u.x==v.x || u.y==v.y ||
            std::abs(u.x-v.x)>=10 || std::abs(u.y-v.y)>=10) return;
        if(u.x>v.x) std::swap(u,v);
        for(float offset:{0.f,u.w}) {
            for(int x=first(u.x+offset);x<first(v.x+offset);++x) {
                float t=std::clamp(((x+.5f-u.x)-offset)/(v.x-u.x),0.f,1.f);
                float y=u.y+(v.y-u.y)*t;
                int base=x & ~(page-1);
                auto& c=columns[base][x-base];
                Column::merge(survived?c.safe:c.failed,{y,y+u.h});
            }
        }
    }
    std::vector<Span> finish() {
        std::vector<Span> out;
        out.reserve(columns.size()*page);
        for (auto const& [base,row]:columns)
            for(int i=0;i<page;++i) row[i].emit(base+i,out);
        columns.clear();
        return out;
    }
};

// The low bit denotes survival. Bit 1 separates P2, preserving the legacy
// layout of spans and preventing contours from stitching across players.
struct DualMap {
    Map players[2];
    void clear() {for(auto& map:players) map.columns.clear();}
    void sweep(Sample prev,Sample now,bool survived) {
        players[now.player].sweep(prev,now,survived);
    }
    std::vector<Span> finish() {
        auto out=players[0].finish();
        auto second=players[1].finish();
        out.reserve(out.size()+second.size());
        for(auto r:second) {r.safe|=2;out.push_back(r);}
        return out;
    }
    void restore(Span r) {
        if(r.safe<0 || r.safe>3) return;
        players[r.safe>>1].add({float(r.x),r.low,1.f,r.high-r.low},(r.safe&1)!=0);
    }
};
}
