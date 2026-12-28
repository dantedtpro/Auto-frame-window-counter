#include "../src/Pathfinder.hpp"
#include <cassert>
#include <iostream>
using namespace afw::route;
Events solve() {
    Planner p;
    assert(p.accept({}));
    for(int i=0;i<5000;++i) {
        int tick=0;
        for(int gap:{90,234,375,520,667,817,959}) {
            bool good=false;
            for(size_t k=0;k<p.current.size();k+=2)
                if(std::abs(p.current[k]-gap)<=6) good=true;
            if(!good){tick=gap+30;break;}
        }
        if(p.check) p.observed(!tick || tick>p.horizon());
        else if(!tick) {
            assert(human(p.current));
            std::cout<<i<<" trials, "<<p.current.size()<<" edges\n";
            return p.current;
        } else p.failed(tick,false);
        if(!p.probe()) assert(p.next());
    }
    assert(false);return {};
}
int main(){
    assert(!human({1,12}));
    assert(!human({3,15,30}));
    assert(!human({5,20,45,60,85,100,125,140,165,180}));
    assert(human({1,18,45,69,88,110}));
    Flight f;
    assert(!f.flat(4,2,true));
    assert(f.flat(100,2.5,true));
    assert(!f.flat(104,10,true));
    assert(!f.flat(200,10,false));
    Planner p;
    p.push({},120,false,0);
    assert(p.next());
    assert(solve()==solve());
    Trend t;
    t.observe(0,.25);t.observe(4,.26);t.observe(8,.28);
    assert(t.estimate(8)>0 && t.stalled(21) && t.estimate(21)==0);
    t.observe(1200,.29);
    assert(!t.stalled(1200) && t.estimate(1200)==0);
    Planner blocked;
    assert(blocked.accept({}));
    blocked.failed(300,false);
    int attempts=0;
    while(blocked.next()) {
        assert(++attempts<3000);
        blocked.failed(300,false);
    }
    assert(attempts>100);
    Planner stalled;
    stalled.accept({});
    stalled.failed(300,false);
    bool recovered=false;
    for(int i=0;i<3000 && stalled.next();++i) {
        if(stalled.current.front()==300-133) {recovered=true;break;}
        stalled.failed(300,false);
    }
    assert(recovered);
}
