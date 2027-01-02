#include "../src/Framegaps.hpp"
#include <cassert>
using namespace afw::gaps;
int main() {
    assert(Map::first(9000001.f)==9000001 && Map::first(-9000001.f)==-9000001);
    assert(!validSpan({0,1e32f,2e32f,1}));
    // Exact coverage versus a non-memoized rasterizer. Force aliases,
    // changed approach boxes, teleport edges, both lanes and outcomes.
    {
        DualMap fastMap,raw;
        for(int pass=0;pass<12;++pass) for(int t=1;t<1300;++t) {
            auto lane=pass%2;
            Sample a{{float(t%140),float(pass%3),12,12},t-1,lane};
            Sample b{{a.box.x+3,6,12,12},t,lane,t%27==0};
            for(int r=0;r<2;++r) fastMap.sweep(a,b,pass%4<2);
            raw.players[lane].sweep(a,b,pass%4<2);
        }
        auto x=fastMap.finish(),y=raw.finish();
        assert(x.size()==y.size());
        for(std::size_t i=0;i<x.size();++i)
            assert(x[i].x==y[i].x && x[i].safe==y[i].safe && x[i].low==y[i].low && x[i].high==y[i].high);
        Sample b{{40,12,7,12},1299,1};
        fastMap.sweep({},b,true);fastMap.clear();
        fastMap.sweep({},b,true);assert(fastMap.finish().size()==7);
        fastMap.sweep({},b,true);assert(fastMap.finish().size()==7);
    }
    {
        DualMap fast,raw;
        Sample prior{};
        for(int t=0;t<2300;++t) {
            Sample now{{float(std::abs(t-1150))*.75f-256.5f,-2.75f,30,30},t,0,t==230};
            fast.sweep(prior,now,true);
            raw.players[0].sweep(prior,now,true);
            prior=now;
        }
        auto a=fast.finish(),b=raw.finish();
        auto byX=[](auto l,auto r){return l.x<r.x;};
        std::sort(a.begin(),a.end(),byX);std::sort(b.begin(),b.end(),byX);
        assert(a.size()==b.size());
        for(size_t i=0;i<a.size();++i)
            assert(a[i].x==b[i].x && a[i].low==b[i].low && a[i].high==b[i].high);
        fast.restore({-1,-847.25f,1293.625f,3});
        auto tall=fast.finish();
        assert(tall.size()==1 && tall.front().low==-847.25f && tall.front().high==1293.625f && tall.front().safe==3);
    }
    Box players[] = {{1,1,3,3},{3,3,2,2}};
    float area = 0;
    outside({0,0,5,5},players,2,[&](Box b){ area += b.w*b.h; });
    assert(area == 13);
    outside(players[0],players,2,[](Box){ assert(false); });
    Map m;
    m.add({0,10,1,10},true);
    m.add({0,30,1,10},true);
    m.add({0,0,1,50},false);
    m.add({0,12,1,3},false);
    auto v = m.finish();
    assert(v.size()==5 && m.columns.empty());
    assert(v[0].safe && v[1].safe && !v[2].safe);
    assert(v[2].low==0 && v[2].high==10);
    assert(v[3].low==20 && v[3].high==30);
    assert(v[4].low==40 && v[4].high==50);
    m.add({-15,0,30,30},true);
    m.add({-15,45,30,15},true);
    m.add({-15,30,30,15},true);
    m.add({-15,0,30,60},false);
    v = m.finish();
    assert(v.size()==30);
    for(auto r : v) assert(r.safe && r.low==0 && r.high==60);
    m.add({0,0,9,9},false);
    assert(m.finish().size()==9);
    std::vector<Span> slope{{1,11,21,1},{0,10,20,1},{2,12,22,1},{1,50,60,1},{3,0,9,0}};
    int checked=0;
    contours(slope,[&](Span a, Range l, Range r) {
        assert(l.low<=l.high && r.low<=r.high);
        if (a.x==0) assert(r.low==10.5f && r.high==20.5f);
        if (a.x==1 && a.low==11) assert(l.low==10.5f && r.low==11.5f);
        if (a.low==50) assert(l.low==50 && r.low==50);
        if (!a.safe) assert(l.high==9);
        ++checked;
    });
    assert(checked==5);

    Sample start{{0,0,4,4},5,0},end{{3,3,4,4},6,0};
    m.add(start.box,true);
    m.sweep(start,end,true);
    v=m.finish();
    assert(v[1].high==5.5f && v[5].low==1.5f);
    for(auto other:{Sample{{3,3,4,4},6,1},Sample{{3,3,4,4},7,0},Sample{{3,3,3,3},6,0}}) {
        m.add(start.box,true);
        m.sweep(start,other,true);
        assert(m.finish()[1].high==4);
    }
    area=0;
    clip({0,5,{0,5},{0,5}},players,2,[&](Band b){
        area+=(b.end-b.x)*(b.l.high-b.l.low+b.r.high-b.r.low)/2;
    });
    assert(area==13);
    Box block{0,2,5,1};
    area=0;
    clip({0,5,{0,1},{5,6}},&block,1,[&](Band b){
        assert(b.l.low<=b.l.high && b.r.low<=b.r.high);
        area+=(b.end-b.x)*(b.l.high-b.l.low+b.r.high-b.r.low)/2;
    });
    assert(area==4);

    DualMap dual;
    dual.sweep({},{{1,5,3,5},100,0},true);
    dual.sweep({},{{1,5,3,5},100,1},false);
    dual.sweep({},{{1,25,3,5},100,1},true);
    auto both=dual.finish();
    assert(both.size()==9);
    int kinds[4]{};
    for(auto r:both) {++kinds[r.safe]; dual.restore(r);}
    assert(kinds[1]==3 && kinds[2]==3 && kinds[3]==3);
    assert(dual.finish().size()==9);

    Sample pad{{3,10,22,22},40,0},bounce{{6,24,22,22},41,0};
    assert(Map::continuous(pad,bounce));
    bounce.teleport=true;
    assert(!Map::continuous(pad,bounce));
    bounce.teleport=false; bounce.player=1;
    assert(!Map::continuous(pad,bounce));
    // Fast movement of a small hitbox must fill the swept corridor,
    // except when a portal explicitly breaks continuity.
    Sample small{{0,0,2,2},30,0}, fast{{7,7,2,2},31,0};
    m.add(small.box,true);
    m.sweep(small,fast,true);
    v=m.finish();
    assert(v.size()==9 && v[4].low==2.5f && v[4].high==6.5f);
    fast.teleport=true;
    m.add(small.box,true);
    m.sweep(small,fast,true);
    assert(m.finish().size()==4);
    m.add(small.box,true);
    m.sweep(small,{{0,7,2,2},31,0},true);
    v=m.finish();
    assert(v.size()==2 && v[0].low==0 && v[0].high==9);
    std::vector<Span> fork{{0,0,4,1},{1,0,1,1},{1,2,4,1},{1,1,3,3}};
    contours(fork,[](Span a,Range l,Range r){
        if(a.x==0) assert(r.low==0 && r.high==4);
        if(a.safe==3) assert(l.low==1 && l.high==3);
    });
    struct Command {double time;int button;bool p1,down;};
    struct Stream {int end;std::vector<Command> inputs;};
    Stream stream{150,{{15,1,true,true},{29,1,true,false}}};
    auto id=identity(stream);
    stream.inputs[1].time+=.125;
    assert(id!=identity(stream) && nameKey("ABC")!=nameKey("BCA"));
}
