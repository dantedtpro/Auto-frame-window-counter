#include "../src/Forecast.hpp"
#include "../src/SkillLog.hpp"
#include <cassert>
#include <chrono>
using namespace afw::skill;
int main() {
    std::atomic<bool> cancel=false;
    Outcomes log;
    auto file=std::filesystem::temp_directory_path()/("afw3-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".skill");
    Data data;
    data.main.ok={0};
    for(Id id=1;id<=12;++id) {
        Impact hit{id,142,1,id<=6?3:4,8,31.25,13,27,30,30,true};
        if(id>10){hit.died=false;hit.slot=-1;}
        Error sample{id,id<=3?2.:0.,id==4,hit.died?142:-1};
        data.observe(sample);
        assert(append(file,{{{100,7,0},sample}},hit));
    }
    assert(append(file,{},Impact{13,20,2,-1,0,-1,0,0,0,0,true}));
    assert(append(file,{{{100,7,0},{14,0,false,160}}}));
    std::string bad="AFW3 15 2 1 142 1 4 8 30 0 0 20 20 100 7 0 1 0 142";
    std::ofstream(file,std::ios::app)<<bad<<"|"<<afw::gaps::nameKey(bad)<<"\n";
    auto observed=readLog(file,&log);
    assert(log.recent.size()==13 && log.legacy && observed.begin()->second.size()==13);
    assert(log.recent.front().slot==3 && log.recent.front().percent==31.25);
    std::vector<Edge> edges{{100,0,0,0,true,true,data}};
    log.older[1]=142;log.older[12]=142;
    auto f=forecast(edges,log,cancel);
    assert(f.attempts==13 && f.spots.size()==4 && f.unlinked==1);
    auto& b=f.spots.front();
    assert(b.hits==6 && b.causes[Outside]==3 && b.causes[Omitted]==1 && b.causes[Inside]==2);
    assert(f.spots[1].example.slot==4 && f.spots[1].hits==4);
    assert(f.spots[2].causes[Unknown]==1 && f.spots[2].example.player==2);
    assert(f.spots[3].historical && f.spots[3].example.slot==-1);
    cancel=true;assert(forecast(edges,log,cancel).spots.empty());
    std::filesystem::remove(file);
}
