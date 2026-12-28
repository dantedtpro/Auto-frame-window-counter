#include "../src/Paths.hpp"
#include <cassert>
int main() {
    using namespace afw::paths;
    Archive a;
    Key key={10.5,1,false,true};
    std::vector<Point> path={{2,2,5},{3,3,6},{100,100,7}};
    assert(connected(path[0],path[1]) && !connected(path[1],path[2]));
    assert(!connected(path[1],{4,4,8}));
    for(double t:{-2.,-4.,1.,3.,2.}) collect(a,key,t,true,path);
    for(double t:{4.,-1.,-4.}) collect(a,key,t,false,path);
    std::vector<unsigned char> bytes(15,1);
    encode(bytes,a);
    auto b=decode(bytes,15);
    assert(b.size()==1 && b.at(key)[0].shift==-4 && b.at(key)[1].shift==3);
    assert(b.at(key)[2].shift==-1 && b.at(key)[2].points[2].x==100);
    bytes.pop_back();
    assert(decode(bytes,15).empty());
}
