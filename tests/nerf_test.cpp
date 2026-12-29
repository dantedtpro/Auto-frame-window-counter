#include "../src/SmartNerf.hpp"
#include "../src/Framegaps.hpp"
#include <cassert>
using namespace afw::nerf;
struct Edge {double time;bool down,p1=true,hold=false;int button=1;};
int main(){
    auto edits=proposals({{1,0,0},{2,30,0},{3,60,0}});
    assert(edits.front().cost()==100);
    assert(std::is_sorted(edits.begin(),edits.end(),[](auto& a,auto& b){return a.cost()<b.cost();}));
    assert(std::any_of(edits.begin(),edits.end(),[](auto& e){return e.ids.size()==3 && e.dy==-1;}));
    std::vector<Edge> src{{10,true},{12,false},{50,true,false},{81,true},{85,false},{86,false,false},{92,true},{95,false}},dst;
    auto keys=neighbors(src,3);
    assert((keys==std::vector<size_t>{3,0,6,2}));
    assert(build(src,dst,{Kind::Shift,3,2},300) && dst[3].time==83 && dst[4].time==86 && dst[5].time==87);
    assert(!build(src,dst,{Kind::Shift,3,7},300));
    assert(build(src,dst,{Kind::Omit,3},300) && dst.size()==6 && !dst[3].p1);
    assert(build(src,dst,{Kind::Both,3},300) && dst.size()==2);
    assert(build(src,dst,{Kind::Bypass,3,1,0},300) && dst[0].time==11 && dst.size()==6);
    src[3].hold=true;
    assert(!build(src,dst,{Kind::Shift,3,4},300));
    auto pairs=proposals({{11,0,0,3,2,1,false},{20,0,60,4,1,1,false}});
    assert(std::any_of(pairs.begin(),pairs.end(),[](auto& e){return e.split && e.dy==-1 && e.sign(0)!=e.sign(1);}));
    assert(std::none_of(pairs.begin(),pairs.end(),[](auto& e){return e.shrink;}));
    std::vector<Edge> side{{10,true,true,false,2},{12,true},{18,false},{20,false,true,false,2}};
    assert(build(side,dst,{Kind::Shift,0,3},100) && dst.back().time==23 && dst.front().time==12);
    Audit a;
    a.keys=keys;
    auto run=[&](int focus,int neighbor,Kind escape=Kind::Shift){
        a.start();
        for(int i=0;i<300;++i){
            auto t=a.trial;
            bool ok=t.kind==Kind::Route || (t.kind==Kind::Shift ?
                std::abs(t.delta)<=(t.index==3?focus:neighbor) || std::abs(t.delta)==5 : t.kind==escape);
            auto v=a.accept(ok);
            if(v!=Verdict::More)return v;
        }
        std::abort();
    };
    assert(run(2,2)==Verdict::Already);
    assert(run(1,2,Kind::Omit)==Verdict::Invalid);
    assert(run(1,2)==Verdict::Pass && a.measured.front().width()==3);
    a.baseline=a.measured;
    assert(run(1,2)==Verdict::Reject);
    assert(run(2,1)==Verdict::Reject);
    for(auto k:{Kind::Omit,Kind::Silence,Kind::Hold,Kind::Both,Kind::ShortHold,Kind::LateHold,Kind::Bypass})assert(run(2,2,k)==Verdict::Reject);
    assert(run(2,2)==Verdict::Pass && a.measured.front().width()==5);
    assert(!afw::gaps::validSpan({5,1,NAN,0}));
    assert(!afw::gaps::validSample({9,2}));
    assert(afw::gaps::validSample({1e30f,-1e30f}));
}
