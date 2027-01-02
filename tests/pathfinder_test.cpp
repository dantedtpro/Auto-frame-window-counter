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
    assert(human({10,20,60,85,110,125,160,190,210,218,260,285}));
    assert(!human({1,6}));
    assert(!human({3,11,22}));
    assert(human({1,12,23,34,48,62}));
    Events rapid;
    for(int i=0;i<11;++i){rapid.push_back(10+i*21+i%3);rapid.push_back(19+i*21+i%4);}
    assert(!human(rapid));
    assert(human(fitGuide(rapid)));
    Planner repair;
    repair.current=repair.guide={30,42,70,110,220,255};
    repair.failed(125,false);
    ++repair.trials;
    assert(repair.next() && repair.current==Events({30,42,70,109,220,255}));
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
    Live live;live.enabled=true;live.begin(1);
    for(int i=0;i<350;i++)live.current[0].add(float(i),0,i,false);
    assert(live.current[0].count==96);
    live.current[0].add(800,1,351,true);
    live.collision(false,8,352,801,1);
    live.begin(2);
    assert(live.failed.count==96 && live.failed.at(95).cut && !live.current[0].count && live.impact);
    Trend t;
    t.observe(0,.25);t.observe(4,.26);t.observe(8,.28);
    assert(t.estimate(8)>0 && t.stalled(21) && t.estimate(21)==0);
    t.observe(1200,.29);
    assert(!t.stalled(1200) && t.estimate(1200)==0);
    Trend burst;
    burst.observe(.1,.02);
    burst.observe(.2,.75);
    assert(!burst.estimate(7.) && burst.stalled(13.));
    burst.observe(14.,.76);
    assert(!burst.estimate(21.));
    burst.observe(22.,.78);
    assert(burst.estimate(22.)>0.);
    Tolerance patches;
    Events patched,reference;
    for(auto edges : {Events{10,20,35,40},Events{2,3,9,12},Events{6,15,27}}) {
        patches.begin(edges);
        while(patches.active()) {
            bool valid=patches.trial(reference);
            assert(patches.patchTrial(patched)==valid && reference==patched);
            patches.advance();
        }
    }
    Tolerance boundary;
    boundary.begin({10,156});
    boundary.passed=1;
    boundary.begin({10,175});
    assert(boundary.index==0);
    Trend average;
    for(int i=0;i<=6;++i) average.observe(10.*i,.1+.05*i);
    assert(std::abs(average.estimate(60)-120.)<1.e-6);
    assert(average.estimate(72)==0 && average.stalled(72));
    Planner sliced;
    sliced.push({},180,false,0);
    assert(!sliced.next(0) && sliced.yielded);
    assert(sliced.next(96) && !sliced.yielded);
    Planner guided;
    guided.guide={80,100,210,235,275,300};
    guided.push({},120,false,0);
    assert(guided.next() && guided.current==Events({90,124,210,235,275,300}));
    assert(guided.next() && guided.current.size()==2);
    Planner paired;
    paired.push({},300,false,0);
    bool pairFound=false;
    for(int i=0;i<8 && paired.next();++i) {
        ++paired.trials;
        assert(human(paired.current));
        if(paired.current.size()>=3) {pairFound=true;break;}
        paired.failed(300,false);
    }
    assert(pairFound);
    Planner preference;
    preference.push({10,32},150,false,0);
    preference.push({20,42},145,false,2);
    assert(preference.next() && preference.parentTick==145);
    Planner entry;
    entry.push({30,48,67,80,99,113,131,144},150,false,2);
    entry.push({40,57},150,false,0);
    assert(entry.next() && entry.current.front()==30);
    Planner continuation;
    continuation.parentTick=120;
    continuation.edit=0;
    continuation.current={90,112};
    continuation.failed(184,false);
    assert(continuation.probe());
    assert(continuation.finishProbe(184) && continuation.check==2);
    assert(continuation.probe() && continuation.current.front()==93);
    assert(continuation.finishProbe(192) && !continuation.probe());
    assert(continuation.beam.front().margin==2);
    assert(!human({1,16,37,58,90,105,126,147,179,194,215,236,268}));
    Tolerance audit;
    audit.begin({40,68,300});
    Events shifted;
    for(int i=0;i<8;++i){assert(audit.trial(shifted));audit.advance();}
    audit.begin({40,68,310});
    assert(audit.index==2);
    audit.begin({40,65,310});
    assert(audit.index==0);
    Planner approach;
    approach.push({},650,false,0);
    approach.beam.front().transition=500;
    approach.beam.front().cursor=22;
    assert(approach.next() && approach.current==Events({292,492}));
    Planner rewind;
    Events old={60,80,160,186,348,370,428,455};
    rewind.push(old,500,false,0);
    bool earlierFound=false;
    for(int n=0;n<32;++n) {
        ++rewind.trials;
        assert(rewind.next());
        if(rewind.current==Events({56,76,160,186,348,370,428,455})) {
            assert(rewind.edit==0 && rewind.parentTick==500);
            earlierFound=true;
            break;
        }
        rewind.failed(500,false);
    }
    assert(earlierFound);
    Planner joint;
    Node jointBase{{40,64,120,152},230};
    assert(joint.coupled(jointBase));
    assert(joint.current==Events({37,61,123,155}));
    assert(human(joint.current));
    // A hold starts 300 ticks before the obstacle. Neither edge
    // alone survives. Exercise the planner, not just its generator.
    Planner distant;
    distant.accept({});
    distant.failed(520,true);
    bool reached=false;
    while(distant.trials<4096) {
        if(!distant.next(32)) {if(distant.yielded)continue;break;}
        ++distant.trials;
        auto& e=distant.current;
        if(e.size()==2 && std::abs(e[0]-220)<=2 && std::abs(e[1]-446)<=2) {reached=true;break;}
        distant.failed(520,true);
    }
    std::cout<<"Long hold trials "<<distant.trials<<std::endl;
    assert(reached);
    for(int shift=-25;shift<26;++shift) {
        Events lane;
        for(int i=0;i<70;++i) {
            lane.push_back(50+80*i+3*(i%3));lane.push_back(lane.back()+19+i%5);
        }
        assert(human(lane));
        for(std::size_t j=0;j<lane.size();++j) {
            auto e=lane;e[j]+=shift;
            assert(human(e)==humanSuffix(e,j));
        }
    }
    Planner group;
    group.guide=group.current={60,80,120,142,222,246,380,401};
    group.keepGuide(280);
    int budget=32;
    assert(group.retimeGroup(budget));
    assert(group.current==Events({60,80,118,140,220,244,380,401}));
    assert(group.retimeGroup(budget));
    assert(group.current==Events({60,80,118,140,220,244,378,399}));
    Planner dual;
    dual.otherTrack({80,111});
    assert(dual.accept({60,84}) && !dual.accept({60,84}));
    dual.otherTrack({82,113});
    assert(dual.accept({60,84}));
    dual.otherTrack({80,111});
    assert(!dual.accept({60,84}));
    assert(usablePrefix({40,64,120,152,155,173})==jointBase.edges);
    assert(balancedGuide({}).empty());
    assert(balancedGuide({100,103})==Events({99,105}));
    assert(balancedGuide({1,1,4,6})==Events({1,7,21,27}));
    assert(balancedGuide({100,140,200,230})==Events({100,140,200,230}));
    Events rhythm;
    for(int i=0;i<128;++i) {
        rhythm.push_back(40+i*32);
        rhythm.push_back(52+i*32);
    }
    auto fitted=fitGuide(rhythm);
    assert(fitted.size()==rhythm.size() && human(fitted));
    assert(fitGuide(fitted)==fitted);
    // Both edges must land inside their five-tick intervals before
    // the collision changes. Count discovery separately from verification.
    int pairs=0,work=0;
    for(int i=0;i<64;++i) {
        Planner search;
        assert(search.accept({}));
        search.failed(300,false);
        int a=119+i*43%80,b=218+i*17%74;
        while(search.trials<4096) {
            if(!search.next(32)) {if(search.yielded)continue;break;}
            ++search.trials;
            auto const& e=search.current;
            if(e.size()>=2 && std::abs(e[0]-a)<=2 && std::abs(e[1]-b)<=2) {
                ++pairs;break;
            }
            search.failed(300,false);
        }
        work+=search.trials;
    }
    std::cout<<pairs<<"/64 joint targets, "<<work<<" trials"<<std::endl;
    assert(pairs==64);
    Planner prune;
    prune.rejectPrefix({40,60,300,320},180);
    assert(!prune.accept({40,60,220,240}));
    assert(prune.accept({40,60,180,200}));
    assert(prune.accept({41,60,220,240}));
    TimingCache timings;
    timings.remember({20,34,150},{40,61},100);
    assert(timings.known({20,34,170},{40,61,120},100));
    assert(!timings.known({20,34,170},{40,62},100));
    assert(!timings.known({20,34,170},{40,61},101));
    assert(!timings.known({20,34,96},{40,61},100));
    History history;
    Events longRoute;
    for(int i=0;i<900;++i) longRoute.push_back(40*i+4);
    assert(history.add(longRoute));
    for(int i=1;i<=3000;++i) {
        ++longRoute.back();
        assert(history.add(longRoute));
    }
    longRoute.back()-=3000;
    assert(!history.add(longRoute) && history.blocks.size()<3100);
    Planner fragile;
    fragile.rejectTiming({40,60,300},0,120);
    assert(fragile.blocked({42,60,550}));
    assert(!fragile.blocked({43,60,550}));
    assert(!fragile.blocked({42,61,550}));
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

    int total=0, maxTrials=0;
    for(int air=0;air<2;++air) for(int lead=5;lead<=185;lead+=4) {
        Planner test;
        assert(test.accept({}));
        test.failed(300,air);
        bool found=false;
        while(test.trials<1600 && test.next()) {
            ++test.trials;
            if(std::abs(test.current.front()-(300-lead))<=2) {found=true;break;}
            test.failed(300,air);
        }
        assert(found);
        total+=test.trials;
        maxTrials=std::max(maxTrials,test.trials);
    }
    std::cout<<"92 five-tick targets: "<<total<<" trials, max "<<maxTrials<<std::endl;
    assert(total<4000 && maxTrials<100);
}
