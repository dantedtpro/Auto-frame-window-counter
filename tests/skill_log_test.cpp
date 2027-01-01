#include "../src/SkillLog.hpp"
#include <cassert>
#include <chrono>
int main(){
    using namespace afw::skill;
    auto dir=std::filesystem::temp_directory_path()/("afw-skill-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto file=dir/"player.skill";
    Key k{100.5,7,2};
    for(Id i=1;i<=60;++i)assert(append(file,{{k,{i,.25,i%2==0}}}));
    std::ofstream(file,std::ios::app)<<"broken record";
    assert(append(file,{{k,{61,-2,false}}}));
    auto values=readLog(file);
    assert(values.size()==1 && values.at(k).size()==48 && values.at(k).front().attempt==14);
    std::string legacy="AFW1 62 1 100.5 7 2 0.25 0";
    std::ofstream(file,std::ios::app)<<"\n"<<legacy<<"|"<<afw::gaps::nameKey(legacy)<<"\n";
    assert(append(file,{{k,{63,-2,false,199}}}));
    auto mixed=readLog(file);
    assert(mixed.at(k).at(46).attempt==62 && mixed.at(k).at(46).death==-1);
    assert(mixed.at(k).back().death==199);
    Data d;d.observe({61,-2,false});d.observe({62,2,false});
    merge(d,values.at(k));
    assert(d.samples.size()==48 && d.samples.back().attempt==62 && d.samples.front().attempt==15);
    assert(append(file,{{k,{66,0,false}}}));
    assert(append(file,{{k,{64,0,false}}}));
    auto ordered=readLog(file).at(k);
    assert(ordered.size()==48 && ordered[46].attempt==64 && ordered.back().attempt==66);
    std::filesystem::remove(file);std::filesystem::remove(dir);
}
