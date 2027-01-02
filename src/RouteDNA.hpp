#pragma once
#include "Pathfinder.hpp"
#include <cstdint>
#include <array>
#include <sstream>
#include <unordered_map>
#include <limits>
#include <string>
#include <locale>

namespace afw::dna {
using Id=std::uint64_t;
inline Id mix(Id h,Id v) { return (h^v)*1099511628211ULL; }
// Quantized velocities and dimensions. No engine pointers leave the game thread.
struct Context {
    Id revision=0, geometry=0;
    int tick=0, mode=0, flags=0, size=0, gravity=0, vx=0, vy=0;
    bool risky=false;
    Id bucket() const {
        Id key=mix(mix(mix(mix(mix(geometry,mode),flags),size),gravity),vx<0);
        return risky?mix(mix(mix(key,revision),tick),vy):key;
    }
    bool valid() const {
        return revision && geometry && tick>=0 && tick<100000000 && mode>=0 && mode<8 &&
            flags>=0 && flags<256 && size>0 && size<=500 && gravity>=-100000 && gravity<=100000 &&
            vx>=-10000 && vx<=10000 && vx!=0 && vy>=-100000 && vy<=100000;
    }
};
struct Pattern {
    Context at;
    route::Events offsets;
    bool solved=false;
    bool valid() const {
        if(offsets.size()==8) {
            int regular=0;
            for(int i=2;i<8;i+=2)
                regular+=std::abs((offsets[i+1]-offsets[i])-(offsets[1]-offsets[0]))<=1 &&
                         std::abs((offsets[i]-offsets[i-2])-(offsets[2]-offsets[0]))<=1;
            if(regular==3)return false;
        }
        return at.valid() && offsets.size()%2==0 && offsets.size()>=2 && offsets.size()<=8 &&
            offsets.front()<=64 && offsets.back()<=288 && route::human(offsets);
    }
};
inline bool compatible(Context const& a,Context const& b) {
    return a.valid() && b.valid() && a.mode==b.mode && a.flags==b.flags &&
        a.geometry==b.geometry && a.size==b.size && a.gravity==b.gravity &&
        a.vx*b.vx>0 && std::abs(a.vx-b.vx)*5<=std::abs(a.vx) &&
        std::abs(a.vy-b.vy)<=4 &&
        a.risky==b.risky && (!(a.risky||b.risky) || (a.revision==b.revision && a.tick==b.tick &&
          a.vx==b.vx && a.vy==b.vy));
}
inline route::Events adapt(Pattern const& p,Context const& to,route::Events const& base,bool relative=false) {
    if(!p.valid() || !compatible(p.at,to)) return {};
    auto end=std::upper_bound(base.begin(),base.end(),to.tick);
    if((end-base.begin())%2) return {};
    route::Events e(base.begin(),end);
    for(int dt:p.offsets) e.push_back(to.tick+(relative?dt:int(std::lround(double(dt)*p.at.vx/to.vx))));
    return route::human(e)?e:route::Events{};
}
struct Bank {
    std::unordered_map<Id,std::vector<Pattern>> index;
    std::array<bool,8> modes{};
    std::size_t count=0;
    void add(Pattern p) {
        if(!p.valid() || count>=32768) return;
        modes[p.at.mode]=true;
        auto& list=index[p.at.bucket()];
        for(auto& old:list) if(old.at.revision==p.at.revision && old.at.tick==p.at.tick &&
            old.offsets==p.offsets && old.at.vx==p.at.vx && old.at.vy==p.at.vy && compatible(old.at,p.at)) {old.solved|=p.solved;return;}
        if(list.size()>=24) {
            if(p.solved)for(auto& old:list)if(!old.solved){old=std::move(p);break;}
            return;
        }
        list.push_back(std::move(p));++count;
    }
};
inline std::string encode(std::vector<Pattern> const& patterns) {
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"AFW-DNA 1 240 22091\n";
    for(auto const& p:patterns) if(p.valid()) {
        auto& a=p.at;
        out<<a.revision<<' '<<a.geometry<<' '<<a.tick<<' '<<a.mode<<' '<<a.flags<<' '
           <<a.size<<' '<<a.gravity<<' '<<a.vx<<' '<<a.vy<<' '<<a.risky<<' '<<p.solved<<' '<<p.offsets.size();
        for(auto t:p.offsets)out<<' '<<t;
        out<<'\n';
    }
    return out.str();
}
inline void decode(Bank& bank,std::string const& text) {
    if(text.size()>1024*1024) return;
    std::istringstream stream(text);
    std::string line;
    if(!std::getline(stream,line)||line!="AFW-DNA 1 240 22091") return;
    while(std::getline(stream,line) && bank.count<32768) {
        if(line.size()>256) continue;
        std::istringstream in(line);in.imbue(std::locale::classic());
        Pattern p;auto& a=p.at;int n;
        if(!(in>>a.revision>>a.geometry>>a.tick>>a.mode>>a.flags>>a.size>>a.gravity>>a.vx>>
             a.vy>>a.risky>>p.solved>>n) || n<2 || n>8) continue;
        p.offsets.resize(n);
        for(int& t:p.offsets) if(!(in>>t) || t<1 || t>288) {in.setstate(std::ios::failbit);break;}
        std::string junk;
        if(in && !(in>>junk)) bank.add(std::move(p));
    }
}
}
