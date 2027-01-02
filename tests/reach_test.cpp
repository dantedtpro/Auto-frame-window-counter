#include "../src/Reach.hpp"
#include <cassert>
#include <iostream>
using namespace afw::reach;
int main(){
    std::atomic<bool> cancel{false};
    {
        Field r;
        r.start={100,0,100,0,-1,0,10,true,false};r.impact=190;
        contact(r.cues,cueFor(36),100,0,-1,10,41,51,-5,5);
        assert(r.cues.front().enter==39 && r.cues.front().center==54 && r.cues.front().leave==69);
        r.original={105,118,200,214};
        Solver orb(r,cancel,1);orb.contacts();
        assert(orb.out.options.front().events==Events({154,164,200,214}));
        assert(orb.plan.knots[18]==54);
        for(int i=1;i<=64;++i)assert(orb.plan.knots[i]>orb.plan.knots[i-1]);
        r.prefix={90};r.original={90,112};
        Solver pressed(r,cancel,1);pressed.contacts();
        assert(pressed.out.options.front().events==Events({148,154,164}));
        assert(pressed.fits({102,110,118}) && !pressed.fits({101,109,119}));
        r.prefix.clear();r.original.clear();
        r.cues.push_back({Cue::Orb,72,80,88,0});
        Solver pair(r,cancel,1);pair.contacts();
        assert(pair.out.options.front().events==Events({154,164,180,191}));
        r.boxes={{90,110,-30,-10,true,false}};
        Solver ledge(r,cancel,2);
        auto p=ledge.root;double cost=0;
        for(int t=1;t<30;++t)assert(ledge.step(p,t,false,cost));
        assert(!p.floor && p.y<0);
        Portfolio history;
        for(int i=0;i<150;++i){
            Start s{i,4,float(i),0,0,0,15,false,false};
            if(i>=40)s.dual=true;
            if(i>=70)s.half=8;
            if(i>=85)s.gravity=2;
            if(i>=100)s.x+=float(i-100);
            history.record(0,s);
        }
        int bends=0;
        assert(history.approach(0,150,bends)==101);
        assert(!history.past[0][40].valid && !history.past[0][70].valid && !history.past[0][85].valid);
        history.resetSamples();assert(history.approach(0,150,bends)==1);
        // A wave with |dy|=1/tick and an earlier edge tested at +/-1
        // needs two extra units on BOTH gates. 12 ticks cannot cover 14.
        int feasible=0;
        for(int y=-38;y<=38;++y)for(int z=-38;z<=38;++z)
            if(y+2<=-5 && z-2>=5 && std::abs(z-y)<=132-120)++feasible;
        assert(!feasible);
    }
    {
        Portfolio hist;
        Field sample;sample.start={1,4,1,-1.25f,1,-1.25f,15};sample.impact=38;
        for(int t=0;t<=37;++t)hist.record(0,{t,4,float(t),-1.25f*t,0,0,15});
        hist.calibrate(sample,0,{});
        assert(sample.fit.delta[0]==-16 && sample.fit.delta[1]==0);
        Solver tuned(sample,cancel,1);
        auto p=tuned.root;double cost=0;
        assert(tuned.step(p,1,false,cost) && p.y==-80);
        hist.resetSamples();hist.calibrate(sample,0,{});
        assert(sample.fit.delta[0]==0);
        Residuals mixed;
        for(int i=0;i<18;++i)mixed.add(i<12?2:-2);
        assert(mixed.correction(3)==0);
    }
    Field f;
    f.start={100,4,0,0,1,-1,4,false,false};
    f.impact=175;
    f.boxes={{0,192,-100,-36,false,false},{0,192,36,100,false,false},
             {45,50,-36,0,false,false},{95,100,0,36,false,false},{145,150,-36,0,false,false}};
    Solver graph(f,cancel,7);
    assert(graph.evaluate({})>=100);
    graph.graph();graph.refine();
    auto& st=graph.out.stats;
    std::cout<<"reachable "<<st.reachable<<" viable "<<st.viable<<" A* "<<st.astar
             <<" refined "<<st.refined<<" options "<<graph.out.options.size()<<std::endl;
    assert(st.reachable>0 && st.viable>0 && st.astar>1 && st.refined>0);
    assert(!graph.out.options.empty() && graph.out.options.front().score<100.);
    auto best=graph.out.options.front();
    for(int t:best.events)std::cout<<t<<" ";
    std::cout<<std::endl;
    Solver mc(f,cancel,42);
    mc.monte();mc.refine();
    auto& m=mc.out.stats;
    std::cout<<"MCTS "<<m.rollouts<<" reused "<<m.reused<<" candidates "<<mc.out.options.size()<<std::endl;
    assert(m.rollouts==256 && m.reused>0 && !mc.out.options.empty());
    Conflict c{{12,32},{18,28},48};
    assert(c.matches({12,32,60},{18,28,70}));
    assert(!c.matches({12,32,47},{18,28}));
    assert(!c.matches({12,32},{18,29}));
    Portfolio port;
    port.start(f);
    for(int i=0;port.work->done!=2 && i<5000;i++)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(port.work->done==2);
    port.collect();assert(!port.ready.empty());
    afw::route::Planner p;
    assert(!port.propose(p,{1,22},0));
    port.learn(port.ready.front().inputs,{},0,292);
    assert(port.propose(p,{},0) && port.blocked==1 && afw::route::human(p.current));
    for(int i=0;i<24;++i)port.start(f);
    port.cancel();assert(port.work->cancel);
    cancel=true;
    Solver halted(f,cancel,9);halted.graph();halted.monte();halted.refine();
    assert(!halted.out.stats.expanded && halted.out.options.empty());
}
