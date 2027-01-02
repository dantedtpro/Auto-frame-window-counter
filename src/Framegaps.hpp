#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <bit>
#include <cstdint>
#include <string_view>
#include <cstddef>
#include <unordered_map>
#include <vector>

namespace afw::gaps {
// Do not display a map for a different input stream. Position metadata
// is filled by replay and must not change the identity.
template<class Run> std::uint64_t identity(Run const& run) {
    std::uint64_t id=1469598103934665603ULL;
    auto add=[&](std::uint64_t value){id=(id^value)*1099511628211ULL;};
    add(run.end);
    for(auto const& edge:run.inputs) {
        add(std::bit_cast<std::uint64_t>(double(edge.time)));
        add(std::uint64_t(edge.button)*4+2*edge.p1+edge.down);
    }
    return id;
}
inline std::uint64_t nameKey(std::string_view name) {
    std::uint64_t id=1469598103934665603ULL;
    for(unsigned char c:name) id=(id^c)*1099511628211ULL;
    return id;
}
struct Box { float x, y, w, h; bool operator==(Box const&) const = default; };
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

struct Sample { Box box; int tick, player; bool teleport=false; bool operator==(Sample const&) const = default; };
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
inline bool validSpan(Span const& r) {
    return r.x>-11000000 && r.x<11000000 && r.safe>=0 && r.safe<=3 &&
        std::abs(r.low)<11000000.f && std::abs(r.high)<11000000.f && r.high>r.low;
}
inline bool validSample(Range const& r) {
    return (r.low==1e30f && r.high==-1e30f) ||
        (std::isfinite(r.low) && std::isfinite(r.high) && r.low<=r.high);
}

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
    // Match both ends of each edge symmetrically. At a fork the lower
    // and upper boundaries may belong to different children.
    auto closest=[&](std::size_t i,int dir,bool upper) {
        auto const& a=spans[i];
        auto best=spans.size();
        float distance=3.00001f;
        for(auto j=std::ptrdiff_t(i)+dir;j>=0 && std::size_t(j)<spans.size();j+=dir) {
            auto const& b=spans[j];
            if(b.x==a.x) continue;
            if(b.x!=a.x+dir) break;
            if(a.safe!=b.safe || a.high<=b.low || b.high<=a.low) continue;
            float d=std::abs(upper?a.high-b.high:a.low-b.low);
            if(d<distance) {best=std::size_t(j);distance=d;}
            else if(d==distance) best=spans.size();
        }
        return best;
    };
    for(std::size_t i=0;i<spans.size();++i) {
        auto const& a=spans[i];
        auto side=[&](int dir) {
            Range r{a.low,a.high};
            for(bool upper:{false,true}) {
                auto j=closest(i,dir,upper);
                if(j==spans.size() || closest(j,-dir,upper)!=i) continue;
                auto const& b=spans[j];
                if(upper) r.high=(a.high+b.high)*.5f;
                else r.low=(a.low+b.low)*.5f;
            }
            return r.high>=r.low?r:Range{a.low,a.high};
        };
        draw(a,side(-1),side(1));
    }
}

struct Map {
    static constexpr int page=128;
    std::unordered_map<int, std::array<Column,page>> columns;
    static int first(float x) {return static_cast<int>(std::ceil(double(x)-.5));}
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
    static bool continuous(Sample a,Sample b) {
        auto u=a.box,v=b.box;
        return !b.teleport && std::int64_t(b.tick)==std::int64_t(a.tick)+1 && a.player==b.player &&
            u.w==v.w && u.h==v.h && valid(v) && valid(u) &&
            std::abs(u.x-v.x)<10 && std::abs(u.y-v.y)<std::clamp(u.h,10.f,32.f);
    }
    void sweep(Sample a,Sample b,bool survived) {
        add(b.box,survived);
        auto u=a.box,v=b.box;
        if(!continuous(a,b)) return;
        if(u.x>v.x) std::swap(u,v);
        float dx=v.x-u.x,dy=v.y-u.y;
        if(dx<=u.w && std::abs(dy)<=u.h && (dx==0 || dy==0)) return;
        // The two sampled boxes cover the middle if they overlap in Y.
        // Otherwise integrate the full vertical interval at every column.
        auto fill=[&](int begin,int end) {
            for(int x=begin;x<end;++x) {
                float offset=float((x+.5)-u.x);
                float enter=dx==0?0.f:std::clamp((offset-u.w)/dx,0.f,1.f);
                float leave=dx==0?1.f:std::clamp(offset/dx,0.f,1.f);
                float y0=u.y+dy*enter, y1=u.y+dy*leave;
                int base=x & ~(page-1);
                auto& c=columns[base][x-base];
                Column::merge(survived?c.safe:c.failed,{std::min(y0,y1),std::max(y0,y1)+u.h});
            }
        };
        if(dx>=u.w || std::abs(dy)>u.h) fill(first(u.x),first(v.x+v.w));
        else {
            fill(first(u.x),first(v.x));
            fill(first(u.x+u.w),first(v.x+v.w));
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
    // Map data only grows until clear/finish. An exact duplicate segment
    // cannot add coverage. Index by tick, compare both endpoints (including
    // teleport flags), and keep separate rings per outcome and player.
    struct Segment { Sample before{},after{}; };
    std::array<std::vector<Segment>,4> recent;
    void clear() {
        for(auto& lane:recent) lane.clear();
        for(auto& map:players) map.columns.clear();
    }
    void sweep(Sample prev,Sample now,bool survived) {
        if(now.player<0 || now.player>1) return;
        auto& lane=recent[2*now.player+int(survived)];
        if(lane.empty()) lane.resize(512);
        auto& segment=lane[std::size_t(now.tick)%lane.size()];
        if(segment.after==now && segment.before==prev) return;
        segment={prev,now};
        auto& map=players[now.player];
        // The prior box must already have been rasterized on this exact
        // player and outcome. On a horizontal run only the leading strip
        // can contribute new columns. Keep teleports and pad arcs separate.
        if(prev.box.y==now.box.y && Map::continuous(prev,now) &&
           lane[std::size_t(prev.tick)%lane.size()].after==prev &&
           std::abs(now.box.x-prev.box.x)<=now.box.w) {
            auto a=prev.box,b=now.box;
            int from=Map::first(b.x),to=Map::first(b.x+b.w);
            if(b.x>=a.x) from=Map::first(a.x+a.w);
            else to=Map::first(a.x);
            for(int x=from;x<to;++x) {
                int base=x & ~(Map::page-1);
                auto& col=map.columns[base][x-base];
                Column::merge(survived?col.safe:col.failed,{b.y,b.y+b.h});
            }
            return;
        }
        map.sweep(prev,now,survived);
    }
    std::vector<Span> finish() {
        for(auto& lane:recent) lane.clear();
        auto out=players[0].finish();
        auto second=players[1].finish();
        out.reserve(out.size()+second.size());
        for(auto r:second) {r.safe|=2;out.push_back(r);}
        return out;
    }
    void restore(Span r) {
        if(!validSpan(r)) return;
        // A merged column can exceed the size of any individual icon.
        // Restoring it as a hitbox loses tall ranges and rounds endpoints.
        int base=r.x & ~(Map::page-1);
        auto& col=players[r.safe>>1].columns[base][r.x-base];
        Column::merge((r.safe&1)?col.safe:col.failed,{r.low,r.high});
    }
};
}
