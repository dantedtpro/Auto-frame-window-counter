#pragma once
#include "Skill.hpp"
#include "Framegaps.hpp"
#include <map>
#include <tuple>
#include <fstream>
#include <filesystem>

namespace afw::skill {
// One append-only record per attempt. Keep a damaged/truncated line
// untouched. A checksum and a leading newline isolate the next attempt.
using Key=std::tuple<double,int,int>; // tick, button + player + direction, mode
using Observations=std::map<Key,std::vector<Error>>;
struct Entry {Key key; Error error;};
template<class Row> Key key(Row const& r) {
    return {r.time,r.button*4+2*int(r.p1)+int(r.down),r.mode};
}
inline bool append(std::filesystem::path path,std::vector<Entry> const& entries,Impact impact={}) {
    if(impact.attempt && !impact.valid())return false;
    if(entries.empty() && !impact.attempt)return true;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(),ec);
    if(ec)return false;
    std::ostringstream row;row.imbue(std::locale::classic());
    row<<std::setprecision(17);
    if(impact.attempt) {
        row<<"AFW3 "<<impact.attempt<<' '<<entries.size()<<' '<<impact.died<<' '<<impact.tick
           <<' '<<impact.player<<' '<<impact.slot<<' '<<impact.type<<' '<<impact.percent
           <<' '<<impact.x<<' '<<impact.y<<' '<<impact.w<<' '<<impact.h;
    } else row<<"AFW2 "<<entries.front().error.attempt<<' '<<entries.size();
    for(auto& x:entries) {
        auto [tick,code,mode]=x.key;
        row<<' '<<tick<<' '<<code<<' '<<mode<<' '<<x.error.delta<<' '<<x.error.missed<<' '<<x.error.death;
    }
    auto text=row.str();
    std::ofstream out(path,std::ios::binary|std::ios::app);
    out<<'\n'<<text<<'|'<<gaps::nameKey(text)<<'\n';out.close();
    return bool(out);
}
inline Observations readLog(std::filesystem::path path,Outcomes* outcomes=nullptr) {
    Observations out;
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)return out;
    auto end=in.tellg();
    in.seekg(std::max<std::streamoff>(0,std::streamoff(end)-8388608));
    std::string line;
    while(std::getline(in,line)) {
        auto sep=line.rfind('|');
        if(sep==std::string::npos || sep>2000000 ||
           std::to_string(gaps::nameKey(std::string_view(line).substr(0,sep)))!=line.substr(sep+1))continue;
        std::istringstream row(line.substr(0,sep));row.imbue(std::locale::classic());
        std::string tag;Id id;unsigned count;
        if(!(row>>tag>>id>>count) || (tag!="AFW1" && tag!="AFW2" && tag!="AFW3") || !id || count>20000)continue;
        Impact impact;
        if(tag=="AFW3") {
            impact.attempt=id;
            if(!(row>>impact.died>>impact.tick>>impact.player>>impact.slot>>impact.type>>impact.percent
                >>impact.x>>impact.y>>impact.w>>impact.h) || !impact.valid())continue;
        }
        std::vector<Entry> parsed;
        for(unsigned i=0;i<count;++i) {
            double t,delta;int code,mode;bool missed;int death=-1;
            if(!(row>>t>>code>>mode>>delta>>missed) || (tag!="AFW1" && (!(row>>death) || death< -1 || death>100000000)))break;
            if(!std::isfinite(t)||t<0 || t>1.e8 || code<4 || code>15 || mode<0 || mode>7 ||
                !std::isfinite(delta) || std::abs(delta)>24)break;
            if(tag=="AFW3" && death>=0 && (!impact.died || death!=impact.tick))break;
            parsed.push_back({{t,code,mode},{id,delta,missed,death}});
        }
        std::string extra;
        if(parsed.size()!=count || row>>extra)continue;
        if(outcomes) {
            if(tag=="AFW3")outcomes->add(impact);
            else {
                outcomes->legacy=true;
                for(auto& e:parsed)if(e.error.death>0) {
                    outcomes->older[id]=e.error.death;
                    if(outcomes->older.size()>48)outcomes->older.erase(outcomes->older.begin());
                }
            }
        }
        for(auto& entry:parsed) {
            auto& v=out[entry.key];
            auto pos=std::lower_bound(v.begin(),v.end(),id,[](auto const& e,Id key){return e.attempt<key;});
            if(pos!=v.end() && pos->attempt==id)continue;
            v.insert(pos,entry.error);
            if(v.size()>48)v.erase(v.begin());
        }
    }
    return out;
}
inline void merge(Data& d,std::vector<Error> const& older) {
    auto& v=d.samples;
    v.insert(v.end(),older.begin(),older.end());
    std::sort(v.begin(),v.end(),[](auto& a,auto& b){return a.attempt<b.attempt;});
    v.erase(std::unique(v.begin(),v.end(),[](auto& a,auto& b){return a.attempt==b.attempt;}),v.end());
    if(v.size()>48)v.erase(v.begin(),v.end()-48);
}
}
