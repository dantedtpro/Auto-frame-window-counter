#include "../src/RouteDNA.hpp"
#include <cassert>
int main(){
    using namespace afw::dna;
    Context a{5,15,128,4,0,100,900,120,-12,false};
    Pattern p{a,{20,40,88,117},true};
    auto src=encode({p,p});
    Bank b;decode(b,src);assert(b.count==1);
    Context c=a;c.revision=11;c.tick=64;c.vx=110;
    assert(adapt(p,c,{10,30})==afw::route::Events({10,30,86,108,160,192}));
    assert(adapt(p,c,{10,30},true)==afw::route::Events({10,30,84,104,152,181}));
    c.risky=true;assert(adapt(p,c,{}).empty());
    c=a;c.geometry++;assert(!compatible(a,c));
    c=a;c.gravity++;assert(!compatible(a,c));
    c=a;c.flags^=1;assert(!compatible(a,c));
    c=a;c.vy+=10;assert(!compatible(a,c));
    assert(adapt(p,a,{123}).empty());
    c=a;c.risky=true;assert(!compatible(a,c));
    p.offsets={10,24,45,59,80,94,115,129};assert(!p.valid());
    p.offsets={10,24,45};assert(!p.valid());
    p.offsets={2,3};assert(!p.valid());
    Bank old;decode(old,"AFW-DNA 2 240 22091\n"+src);assert(!old.count);
}
