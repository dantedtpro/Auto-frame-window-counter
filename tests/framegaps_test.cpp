#include "../src/Framegaps.hpp"
#include <cassert>
using namespace afw::gaps;
int main() {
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
}
