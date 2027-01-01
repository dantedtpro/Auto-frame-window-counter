#pragma once
#include <algorithm>
#include <map>
#include <cmath>
#include <vector>
#include <cstdint>
#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
#include <limits>

namespace afw::skill {
using Id=std::uint64_t;
constexpr int minimum=8;
// Only a confirmed engine death can populate a collision. A negative
// slot means that the engine did not identify an indexed level object.
struct Impact {
    Id attempt=0;
    int tick=0,player=0,slot=-1,type=0;
    double percent=-1,x=0,y=0,w=0,h=0;
    bool died=false;
    bool geometryValid() const {
        auto coordinate=[](double v){return std::isfinite(v) && std::abs(v)<1.e8;};
        return player>=0 && player<=2 &&
            slot>=-1 && type>=0 && (percent==-1 || (percent>=0 && percent<=100)) &&
            coordinate(x) && coordinate(y) && coordinate(w) && coordinate(h) &&
            w>=0 && h>=0 && (slot<0 || (type && died && w>0 && h>0));
    }
    bool valid() const {return attempt && tick>0 && tick<=100000000 && geometryValid();}
};
struct Outcomes {
    std::vector<Impact> recent;
    bool legacy=false;
    std::map<Id,int> older;
    void add(Impact impact) {
        if(!impact.valid())return;
        auto it=std::lower_bound(recent.begin(),recent.end(),impact.attempt,
            [](auto& x,Id id){return x.attempt<id;});
        if(it!=recent.end() && it->attempt==impact.attempt)return;
        recent.insert(it,impact);
        if(recent.size()>48)recent.erase(recent.begin());
    }
};
struct Error { Id attempt; double delta; bool missed; int death=-1; };
struct Mask {
    double previous=0;
    int div=1;
    std::vector<int> ok;
    // Consecutive samples form one interval. Do not bridge a hole
    // between two components. The sign describes the actual input.
    double distance(double delta,double early,double late) const {
        if(ok.empty() || div<=0) return delta-std::clamp(delta,-early,late);
        double scaled=delta*div;
        auto next=std::lower_bound(ok.begin(),ok.end(),scaled);
        if(next==ok.end()) return delta-double(ok.back())/div;
        if(next==ok.begin()) return delta-double(*next)/div;
        int prev=*(next-1);
        if(*next-prev==1) return 0;
        return delta-double(scaled-prev<=*next-scaled?prev:*next)/div;
    }
    bool hit(double delta) const {
        return std::binary_search(ok.begin(),ok.end(),int(std::lround(delta*div)));
    }
    template<class Search> static Mask capture(Search const& search,int scale,double previous=0) {
        Mask m{previous,scale,{}};
        if(!search.desync)m.ok.assign(search.ok.begin(),search.ok.end());
        std::sort(m.ok.begin(),m.ok.end());
        return m;
    }
};
struct Data {
    std::vector<Error> samples;
    Mask main;
    std::vector<Mask> following;
    double nextTime=0;
    void observe(Error e) {
        if(!e.attempt || !std::isfinite(e.delta) || std::abs(e.delta)>24) return;
        auto pos=std::lower_bound(samples.begin(),samples.end(),e.attempt,
            [](Error const& a,Id id){return a.attempt<id;});
        if(pos!=samples.end() && pos->attempt==e.attempt)return;
        samples.insert(pos,e);
        if(samples.size()>48)samples.erase(samples.begin());
    }
    // Run-length coding preserves disconnected windows without storing
    // a separate JSON element for every sub-tick.
    std::string encode() const {
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<std::setprecision(17)<<"2 "<<samples.size();
        for(auto const& e:samples)out<<' '<<e.attempt<<' '<<e.delta<<' '<<e.missed<<' '<<e.death;
        out<<' '<<nextTime<<' '<<following.size();
        auto emit=[&](Mask const& m) {
            out<<' '<<m.previous<<' '<<m.div<<' '<<m.ok.size();
            for(std::size_t i=0;i<m.ok.size();) {
                auto start=i++;
                while(i<m.ok.size() && m.ok[i]==m.ok[i-1]+1)++i;
                out<<' '<<m.ok[start]<<' '<<i-start;
            }
        };
        emit(main);for(auto const& m:following)emit(m);
        return out.str();
    }
    static Data decode(std::string const& str) {
        if(str.empty() || str.size()>131072)return {};
        std::istringstream in(str);in.imbue(std::locale::classic());
        Data data;int version,n;
        if(!(in>>version>>n)||(version!=1 && version!=2)||n<0||n>48)return {};
        while(n--) {
            Error e{};
            if(!(in>>e.attempt>>e.delta>>e.missed) || (version==2 && (!(in>>e.death) || e.death< -1 || e.death>100000000)) || !e.attempt || !std::isfinite(e.delta) ||
               std::abs(e.delta)>24 || (!data.samples.empty() && e.attempt<=data.samples.back().attempt))return {};
            data.observe(e);
        }
        if(!(in>>data.nextTime>>n)||!std::isfinite(data.nextTime)||n<0||n>32)return {};
        data.following.resize(n);
        auto read=[&](Mask& m) {
            int count;
            if(!(in>>m.previous>>m.div>>count)||!std::isfinite(m.previous)||
                m.div<1 || m.div>16 || count<0 || count>8192)return false;
            while(count) {
                int first,len;
                if(!(in>>first>>len)||first< -8192||first>8192||len<1||len>count ||
                   (!m.ok.empty() && first<=m.ok.back()))return false;
                for(int i=0;i<len;++i)m.ok.push_back(first+i);
                count-=len;
            }
            return true;
        };
        if(!read(data.main))return {};
        for(auto& m:data.following)if(!read(m))return {};
        std::string junk;if(in>>junk)return {};
        return data;
    }
};
}
