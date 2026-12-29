#include "../src/AnalysisPlan.hpp"
#include <cassert>
#include <cstdio>
#include <set>
struct Input { double time; int button=1; bool p1=true, down=true; };
int main() {
    using namespace afw::plan;
    std::vector<int> choices;
    int total = 0;
    for (int click=0; click<450; ++click) {
        candidates(choices,4,4,false);
        assert(choices.size()==3);
        candidates(choices,4,4,true);
        assert(choices.size()==7);
        total += choices.size();
    }
    std::printf("450 refined notes: %d candidate searches\n", total);
    for(int early=0;early<16;++early) for(int late=0;late<16;++late) {
        candidates(choices,early,late,false);
        candidates(choices,early,late,true);
        assert(choices.front()==0 && choices.size()<=8 && choices.size()==std::set<int>(choices.begin(),choices.end()).size());
        for(auto x:choices) assert(x>=-early && x<=late);
    }
    std::vector<Input> run{{120},{200,1,true,false},{300},{355,1,true,false}};
    auto trials = probes(run,500);
    bool first=false, mid=false, tail=false;
    int previous = 0;
    for(auto p:trials) {
        assert(p.press>=previous && p.press<p.release && p.release<p.until && p.until<=500);
        previous=p.press;
        if(p.release<120) first=true;
        else if(p.press>200 && p.release<300) mid=true;
        else if(p.press>355) tail=true;
        else assert(false);
    }
    assert(first && mid && tail);
    assert(probes(std::vector<Input>{{1}}, 200).empty());
    assert(probes(std::vector<Input>{}, 240).size()>5);
    auto two=probes(std::vector<Input>{{12,1,false,true},{185,1,false,false}},300,false);
    assert(!two.empty());
    for(auto p:two) assert(!p.p1 && p.press>185);
    auto changed=run;
    assert(lastChange(run,changed,70)==70);
    changed[0].time=156;
    assert(lastChange(run,changed,70)==156);
    changed.erase(changed.begin(),changed.begin()+2);
    assert(lastChange(run,changed,70)==200);
}
