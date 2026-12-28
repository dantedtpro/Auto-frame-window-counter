#include "../src/TrialCache.hpp"
#include <cassert>
#include <random>
struct Input {double time; int id; bool operator==(Input const&)const=default;};
int main(){
    using namespace afw::trial;
    Cache c;
    std::vector<Input> orig, work;
    for(int i=0;i<900;++i) orig.push_back({double(i/2),i});
    std::mt19937 rng(127);
    for(int run=0;run<10000;++run) {
        c.begin(orig,work,true);
        assert(work==orig);
        int j=rng()%897;
        for(int k=j;k<j+4;++k){
            c.touch(k);
            work[k].time+= (int(rng()%257)-128)/16.;
        }
        auto expected=work;
        std::stable_sort(expected.begin(),expected.end(),[](auto a,auto b){return a.time<b.time;});
        c.finish(orig,work,4.,256,true);
        assert(expected==work);
        if(run%13==0) {c.begin(orig,work,false);work.pop_back();}
    }
    auto trial=[&](double t,int end,bool allow){
        c.begin(orig,work,true); c.touch(4); work[4].time=t;
        c.finish(orig,work,0,end,allow);
        Outcome o{};
        return c.lookup(o) && o.death==9;
    };
    assert(!trial(6,100,true)); c.remember({9,12});
    assert(trial(6,100,true));
    assert(!trial(6,101,true) && !trial(6.0625,100,true) && !trial(6,100,false));
}
