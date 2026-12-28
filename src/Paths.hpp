#pragma once
#include <cstring>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

namespace afw::paths {
struct Point { float x,y; int tick; };
struct Curve { double shift=0; std::vector<Point> points; };
using Key=std::tuple<double,int,bool,bool>;
using Set=std::array<Curve,3>;
using Archive=std::map<Key,Set>;
template<class Input>
Key key(Input const& in){return {in.time,in.button,in.p1,in.down};}

inline bool connected(Point a, Point b) {
    return b.tick==a.tick+1 && std::abs(b.x-a.x)<12 && std::abs(b.y-a.y)<30;
}
inline void collect(Archive& store, Key input, double shift, bool alive, std::vector<Point> const& path) {
    if (!shift || path.size()<2) return;
    int i=alive ? (shift<0 ? 0 : 1) : 2;
    auto& slot=store[input][i];
    if (!slot.points.empty() && (alive ? std::abs(slot.shift)>=std::abs(shift)
                                      : std::abs(slot.shift)<=std::abs(shift))) return;
    slot.shift=shift;
    slot.points=path;
}
// Versioned binary records. Empty or invalid archives simply omit alternatives.
struct Header {
    double time, shift;
    int button, player, down, kind, count, version;
};
template<class Bytes>
void encode(Bytes& out,Archive const& store) {
    auto append=[&](void const* data,std::size_t length){
        auto offset=out.size();
        out.resize(offset+length);
        std::memcpy(out.data()+offset,data,length);
    };
    for(auto const& [k,set]:store) for(int i=0;i<3;++i) {
        auto const& curve=set[i];
        if (curve.points.empty()) continue;
        auto [time,button,p1,down]=k;
        Header h{time,curve.shift,button,int(p1),int(down),i,int(curve.points.size()),1};
        append(&h,sizeof(h));
        append(curve.points.data(),sizeof(Point)*curve.points.size());
    }
}
template<class Bytes>
Archive decode(Bytes const& bytes,std::size_t pos) {
    Archive result;
    while(pos<bytes.size()) {
        Header h{};
        if (bytes.size()-pos<sizeof(h)) return {};
        std::memcpy(&h,bytes.data()+pos,sizeof(h)); pos+=sizeof(h);
        if (h.version!=1 || !std::isfinite(h.time) || !std::isfinite(h.shift) ||
            h.kind<0 || h.kind>2 || h.count<=0 || std::size_t(h.count)>(bytes.size()-pos)/sizeof(Point)) return {};
        auto& curve=result[{h.time,h.button,bool(h.player),bool(h.down)}][h.kind];
        curve.shift=h.shift;
        curve.points.resize(h.count);
        std::memcpy(curve.points.data(),bytes.data()+pos,sizeof(Point)*h.count);
        pos+=sizeof(Point)*h.count;
    }
    return result;
}
}
