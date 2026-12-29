#include "../src/Analyzer.hpp"
#include <cassert>
#include <iostream>
using namespace afw;
int main(){
    int checked=0;
    for(auto mode:{Precision::Normal,Precision::Max,Precision::Deep})
    for(int mask=0;mask<8192;++mask) {
        auto valid=[&](int d){return bool(mask&(1<<(d+6)));};
        std::set<int> expected;
        if(valid(0)){
            expected.insert(0);
            for(int dir:{-1,1}){
                int missed=0;
                for(int i=1;i<=6;++i){
                    if(valid(dir*i)){expected.insert(dir*i); missed=0;}
                    else if(++missed==(mode==Precision::Normal?1:mode==Precision::Max?3:7)) break;
                }
            }
        }
        for(int prior:{0,3,9}){
            Search s(-6,6,16,mode);
            s.seed[0]=s.seed[1]=prior;
            std::set<int> seen;
            while(!s.done){
                assert(s.offset>=-6 && s.offset<=6 && seen.insert(s.offset).second);
                s.report(valid(s.offset));
            }
            assert(s.desync==!valid(0) && s.ok==expected);
            assert(s.split==(!expected.empty() && int(expected.size())!=*expected.rbegin()-*expected.begin()+1));
            ++checked;
        }
    }
    std::cout<<checked<<" seeded and unseeded window scans passed\n";
}
