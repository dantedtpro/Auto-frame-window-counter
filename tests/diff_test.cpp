#include "../src/Diff.hpp"
using namespace afw;
int main() {
    std::vector<Obj> a{{1, 10, 1}, {2, 500, 8}}, b{{1, 10, 1}, {3, 400, 8}};
    struct R {double time; float x,y; bool p1=true,down=true; int mode=0; bool valid()const{return true;}};
    struct Slice {float x,min,max,half;};
    std::vector<R> results{{2,20,100},{8,80,100}};
    std::vector<Slice> route;
    for(int t=0;t<20;++t) route.push_back({float(10*t),99,101,15});
    if(affected({0,64,8,105},results,route)!=0 ||
       affected({0,64,8,700},results,route)!=2 ||
       affected({0,100,8,108},results,route)!=1) return 1;
    auto c = diff(a, b);
    return !(c.any && c.x == 400 && !diff(a, a).any && fpsChance(2, 60) == 0.5 && fpsChance(5, 60) == 1);
}
