#pragma once
#include "Pathfinder.hpp"

namespace afw::reach {
// Tick estimates relative to the last measured state. These are input
// opportunities only. Activation and collision always belong to PlayLayer.
enum class Cue {None, Orb, Dash, Pad, Portal, Speed, Ledge, Hazard, Landing};
inline Cue cueFor(int id) {
    switch(id) {
        case 36:case 84:case 141:case 1022:case 1330:case 1333:case 1594:return Cue::Orb;
        case 1704:case 1751:return Cue::Dash;
        case 35:case 67:case 140:case 1332:return Cue::Pad;
        case 200:case 201:case 202:case 203:case 1334:return Cue::Speed;
        case 10:case 11:case 12:case 13:case 47:case 99:case 101:case 111:
        case 286:case 287:case 660:case 745:case 747:case 749:case 1331:
        case 1933:return Cue::Portal;
        default:return Cue::None;
    }
}
struct Contact { Cue kind; int enter,center,leave; float distance; };
inline void contact(std::vector<Contact>& cues,Cue kind,float x,float y,float vx,float half,
                    float left,float right,float low,float high) {
    if(kind==Cue::None || std::abs(vx)<.05f || !std::isfinite(vx))return;
    float a=(left-half-x)/vx,b=(right+half-x)/vx;
    if(a>b)std::swap(a,b);
    if(!std::isfinite(a+b)||b<1||a>192)return;
    auto tick=[](float t){return int(std::round(std::clamp(t,1.f,192.f)));};
    cues.push_back({kind,tick(a),tick((a+b)*.5f),tick(b),std::max({0.f,low-y,y-high})});
}
struct Segment {
    int width=96,divisor=5,band=12;
    std::array<int,65> knots{};
    std::array<bool,64> focus{};
    Segment(int mode,bool dual,int bends,std::vector<Contact> const& cues) {
        bool dense=dual || bends>=3 || cues.size()>=6;
        if(dense){width=144;band=6;divisor=4;}
        else if(mode==0||mode==5){width=72;divisor=8;}
        else if(mode==1||mode==7){band=8;divisor=6;}
        for(int k=0;k<=64;++k)knots[k]=1+3*k;
        auto aim=[&](int tick){
            int k=std::clamp(tick/3,0,63);
            if(!focus[k] && k)knots[k]=std::clamp(tick,3*k,3*k+2);
            focus[k]=true;
        };
        for(auto c:cues){
            if(c.kind==Cue::Hazard && mode==0)aim(c.enter-24);
            aim(c.center);aim(c.enter);aim(c.leave);
        }
    }
};
}
