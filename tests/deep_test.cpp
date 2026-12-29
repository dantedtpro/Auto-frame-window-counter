#include "../src/DeepProfile.hpp"
#include "../src/Analyzer.hpp"
#include "../src/AnalysisPlan.hpp"
#include <cassert>
#include <map>
#include <variant>
#include <iostream>

struct Options {
    using Value=std::variant<bool,std::int64_t,double,std::string>;
    std::map<std::string,Value> settings,saved;
    template<class T>T getSettingValue(std::string key) {return std::get<T>(settings.at(key));}
    template<class T>void setSettingValue(std::string key,T val) {settings[key]=val;}
    template<class T>void setSavedValue(std::string key,T val){saved[key]=val;}
    template<class T>T getSavedValue(std::string key,T fallback){return saved.contains(key)?std::get<T>(saved.at(key)):fallback;}
};
struct Window {
    double time; int button; bool p1,down;
    float x,y,x2,y2; bool sharedDual;
    bool measured=true;
    bool valid()const{return measured;}
};
int main(){
    using namespace afw;
    Options mod;
    deepSettings([&](auto key,auto value){mod.settings[key]=value;});
    mod.settings["max-window"]=std::int64_t{12};
    mod.settings["subframe"]=std::string("Off");
    ProfileSelection selection{false};
    selection.select(&mod,"Deep");
    assert(!customizedDeep(&mod));
    mod.settings["max-window"]=std::int64_t{23};
    selection.select(&mod,"Deep");
    ProfileSelection reload{true};
    reload.select(&mod,"Deep");
    assert(customizedDeep(&mod) && mod.getSettingValue<std::int64_t>("max-window")==23);
    reload.select(&mod,"Normal");
    assert(mod.getSettingValue<std::string>("subframe")=="Off");
    assert(mod.getSettingValue<std::int64_t>("max-window")==23);
    reload.select(&mod,"Deep");
    assert(!customizedDeep(&mod));
    for(int mask=0;mask<8192;++mask) {
        Search search(-6,6,6,Precision::Deep);
        search.allowOffCenter=true;
        search.seed[0]=6;search.seed[1]=4;
        std::set<int> tried,expected;
        while(!search.done){
            int x=search.offset;
            assert(x>=-6 && x<=6 && tried.insert(x).second);
            bool good=mask&(1<<(x+6));
            if(good)expected.insert(x);
            search.report(good);
        }
        assert(tried.size()==13 && expected==search.ok && search.capped==(expected.size()>6));
    }
    Search original(-6,6,6,Precision::Deep);
    original.report(false);
    assert(original.done && original.desync);
    Window a{24.25,1,true,true,10,20,10,60,true};
    Window b{24.25,1,false,true,10,60,0,0,false};
    std::vector<Window> rows{a,b,a};
    plan::normalizeWindows(rows,false);
    assert(rows.size()==1);
    int labels=0;
    plan::markerPositions(rows[0],[&](float x,float y){assert(x==10 && y==(labels?60:20)); ++labels;});
    assert(labels==2);
    rows={b,a};
    plan::normalizeWindows(rows,false);
    assert(rows.size()==1 && rows.front().sharedDual);
    auto broken=a;broken.measured=false;
    rows={b,broken};
    plan::normalizeWindows(rows,false);
    assert(rows.size()==1 && rows[0].valid() && rows[0].sharedDual && rows[0].y2==20);
    rows={a,b};
    plan::normalizeWindows(rows,true);
    assert(rows.size()==2 && !rows[0].sharedDual);
    a.x2=a.x;a.y2=a.y;
    labels=0;
    plan::markerPositions(a,[&](float,float){++labels;});
    assert(labels==1);
    std::cout<<"8192 Deep masks, profile overrides and dual windows passed\n";
}
