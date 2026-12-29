"""Exercise the route controller with mock GD callbacks, no game or DLL required."""
from pathlib import Path
import tempfile,subprocess
h=Path("src/Session.hpp").read_text()
source=Path("src/Route.cpp").read_text().split("namespace afw {",1)[1]
cpp='''#include <bits/stdc++.h>
#include "Pathfinder.hpp"
namespace afw {
'''+h[h.index("struct Input"):h.index("struct Result")]+'''
struct Result {double time,early,late;bool p1,down,stale;std::string tag;bool valid()const{return true;}};
struct CheckpointObject;
struct State {
 CheckpointObject* loadedCheckpoint=nullptr;
 Run last,analyzed;
 std::vector<Input> queue;
 std::vector<Result> results;
 bool resetting=false,dead=false,completed=false;
 int tick=0,deathTick=0;
 size_t next=0;
} s;
State& state(){return s;}
struct CheckpointObject{};
template<class T> using Ref=T*;
struct Player {
 bool m_wasTeleported=false,m_isOnSlope=false,m_wasOnSlope=false,m_isDashing=false;
 bool m_isRobot=false,m_isSpider=false,m_isBall=false,m_isBird=false,m_isUpsideDown=false;
 double m_yVelocity=0;float getPositionX(){return 1;}
 bool m_isOnGround=false,m_isShip=false,m_isDart=false,m_isSwing=false;float getPositionY(){return 3;}};
int loaded=0, resets=0;
struct PlayLayer {
 struct List {
    CheckpointObject* stored=nullptr;
    int count(){return stored?1:0;}
    void addObject(CheckpointObject* ptr){assert(!stored);stored=ptr;}
    void removeObject(CheckpointObject* ptr){assert(stored==ptr);stored=nullptr;}
 } checkpoints,*m_checkpointArray=&checkpoints;
 struct Level {bool m_twoPlayerMode=false;struct Id {int value(){return 1;}} m_levelID;} l,*m_level=&l;
 struct Game {bool m_isDualMode=false;} m_gameState;
 Player a,b,*m_player1=&a,*m_player2=&b;
 static PlayLayer* get(){static PlayLayer pl;return &pl;}
 float getCurrentPercent(){return s.tick/5.f;}
 void loadFromCheckpoint(CheckpointObject*){++loaded;}
 CheckpointObject* createCheckpoint(){static CheckpointObject c;return &c;}
};
namespace tc { struct PlayerState{
 static PlayerState of(Player*){return {};}
 bool sameMode(Player*)const{return true;}
 void applyTo(Player*){}
}; }
struct Mod {static Mod* get(){static Mod mod;return &mod;} template<class T>T getSettingValue(const char*){return true;}};
std::string result;
void stopBusy(const char* msg){result=msg;}
int directLoads=0;
void restart(){
 auto pl=PlayLayer::get();
 if(auto ptr=pl->checkpoints.stored) {
    if(++directLoads%2) {pl->loadFromCheckpoint(ptr);s.loadedCheckpoint=ptr;}
 }
 s.tick=0;s.next=0;s.dead=s.completed=false;++resets;}
namespace fmt {template<class...Args>std::string format(const char*,Args...){return "test.afw.json";}}
namespace matjson {constexpr int NO_INDENTATION=0;}
struct Json {std::string dump(int){return "native";}};
int written=0;
Json runJson(const Run& r){assert(r.completed && r.imported && !r.inputs.empty());++written;return {};}
std::filesystem::path saveDir(){return ".";}
std::string utf(std::filesystem::path p){return p.string();}
namespace utils::file {struct Status {bool isOk(){return true;}};
Status writeString(std::string p,std::string str){std::ofstream(p)<<str;return {};}}
'''+source+'''
int main(){
 using namespace afw;
 auto pl=PlayLayer::get();
 startRouteSearch(pl);
 int full=0;
 for(int i=0;result.empty() && i<5000;++i){
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick==360){
        bool ok=false;
        for(auto e:s.queue) if(e.down && std::abs(e.time-330)<=6) ok=true;
        if(!ok){s.dead=true;s.deathTick=360;}
    }
    if(s.tick>=500) {s.completed=true; if(job.verify){assert(!job.anchorTick); ++full;}}
    stepRoute();
 }
 assert(!pl->checkpoints.stored && directLoads>0 && loaded==directLoads);
 assert(full==2 && loaded>0 && written==1 && result.starts_with("Verified"));
 assert(std::filesystem::exists("importar/test.afw.json"));
 result.clear();
 startRouteSearch(pl);job.start-=std::chrono::minutes(15);s.tick=4;stepRoute();
 assert(result.empty() && written==1);
 pl->a.m_isShip=pl->a.m_isOnGround=true;
 for(int i=0;i<30;++i){s.tick+=4;stepRoute();}
 assert(!job.flat && job.planner.trials==1);
 pl->a.m_isShip=pl->a.m_isOnGround=false;
 pl->m_gameState.m_isDualMode=true; pl->b.m_isDart=true;
 s.tick=s.deathTick=100;s.dead=true;stepRoute();
 assert(!job.planner.beam.empty() && job.planner.beam.front().airborne);
 pl->m_gameState.m_isDualMode=false;pl->b.m_isDart=false;
 result.clear();s.last.inputs={{100,1,true,true},{140,1,true,false}};
 startRouteSearch(pl);
 for(int i=0;i<11;i++){s.tick=i==10?504:500;s.next=2;s.completed=true;stepRoute();}
 assert(result.empty() && !job.verify && !job.checkpoints && written==1);
 result.clear(); s.last={}; startRouteSearch(pl);
 pl->a.m_isShip=true;
 sampleFlight(pl,20);
 s.tick=96;stepRoute();
 assert(!job.anchors.empty() && !job.flat);
 job.planner.current={110,130};
 launchRoute(pl);
 assert(job.anchorTick==96);
 sampleFlight(pl,116);
 assert(job.flat);
 pl->a.m_isShip=false;
 result.clear(); s.last.inputs={{100,1,true,true},{140,1,true,false}};
 startRouteSearch(pl);
 bool narrow=false,alternative=false;
 for(int i=0;i<10000 && result.empty();++i){
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick==160){
        int press=s.queue.empty()?0:int(s.queue[0].time);
        if(press==100) narrow=true;
        else if(press<102 || press>110){s.dead=true;s.deathTick=160;}
    }
    if(s.tick>=500){
        s.completed=true;
        if(job.verify){assert(s.queue[0].time>=104 && s.queue[0].time<=108);alternative=true;}
    }
    stepRoute();
 }
 assert(narrow && alternative && written==2);
 result.clear();startRouteSearch(pl);
 bool releaseRejected=false;
 for(int i=0;i<10000 && result.empty();++i){
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick==200){
        int up=s.queue.size()<2?0:int(s.queue[1].time);
        if(up!=140 && (up<142 || up>150)){
            if(job.tolerance.active() && job.tolerance.index==1)releaseRejected=true;
            s.dead=true;s.deathTick=200;
        }
    }
    if(s.tick>=500){
        s.completed=true;
        if(job.verify)assert(s.queue[1].time>=144 && s.queue[1].time<=148);
    }
    stepRoute();
 }
 assert(releaseRejected && written==3);
 result.clear();s.last={};pl->l.m_twoPlayerMode=true;pl->m_gameState.m_isDualMode=true;
 startRouteSearch(pl);
 bool checked[2]={};
 for(int i=0;i<30000 && result.empty();++i) {
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(job.tolerance.active()) checked[job.second]=true;
    if(s.tick==160 || s.tick==260){
        bool second=s.tick==260;
        bool good=false;
        for(auto e:s.queue) if(e.p1!=second && e.down && std::abs(e.time-(s.tick-30))<=5)good=true;
        if(!good){routeCollision(second);s.dead=true;s.deathTick=s.tick;}
    }
    if(s.tick>=400)s.completed=true;
    stepRoute();
 }
 assert(written==4 && checked[0] && checked[1]);
 {
 result.clear();s.last={};pl->l.m_twoPlayerMode=true;pl->m_gameState.m_isDualMode=true;
 startRouteSearch(pl);
 bool checked[2]={};
 for(int i=0;i<30000 && result.empty();++i) {
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(job.tolerance.active()) checked[job.second]=true;
    if(s.tick==160 || s.tick==260){
        bool second=s.tick==260;
        bool good=false;
        for(auto e:s.queue) if(e.p1!=second && e.down && std::abs(e.time-(s.tick-30))<=5)good=true;
        if(!good){routeCollision(!second);s.dead=true;s.deathTick=s.tick;}
    }
    if(s.tick>=400)s.completed=true;
    stepRoute();
 }
 assert(written==5 && checked[0] && checked[1]);
 }
 result.clear();pl->l.m_twoPlayerMode=false;startRouteSearch(pl);
 pl->a.m_isShip=true;pl->a.m_isDashing=true;
 sampleFlight(pl,0);sampleFlight(pl,120);assert(!job.flat);
 s.tick=120;stepRoute();assert(job.anchors.empty());
 pl->a.m_isShip=pl->a.m_isDashing=false;
 pl->b.m_isOnSlope=true;s.tick=124;stepRoute();assert(job.anchors.empty());
 pl->b.m_isOnSlope=false;pl->b.m_wasTeleported=true;s.tick=128;stepRoute();assert(job.anchors.empty());
 pl->b.m_wasTeleported=false;
 s.last.inputs={{100,1,true,true},{140,1,true,false}};
 startRouteSearch(pl);
 for(int i=0;i<11;i++){
    s.tick=500;s.next=2;s.completed=true;
    pl->b.m_isSpider=job.verify==2;
    stepRoute();
 }
 assert(written==5 && !job.verify);
 pl->m_gameState.m_isDualMode=false;pl->b.m_isSpider=false;
 result.clear();startRouteSearch(pl);
 s.tick=s.deathTick=600;s.next=2;s.dead=true;stepRoute();
 assert(job.segmentDeath==600 && job.tolerance.active());
 for(int i=0;i<8;++i){
    s.tick=300;s.next=2;stepRoute();
 }
 assert(!job.segmentDeath && !job.tolerance.active());
 job.tolerance.begin({100,140,670,710});
 assert(job.tolerance.index==2);
 for(int i=1;i<=7;++i) assert(job.channel(true,360));
 assert(!job.channel(true,360));
 assert(job.channel(true,500));
 clearRoute();
 job.independent=true;
 job.planner.current={40,64,120,160};
 job.partner.current={52,87};
 job.tolerance.begin(job.planner.current);
 job.tolerance.index=3;job.tolerance.variant=3;
 float before=routeProgress();
 assert(job.timingTotal()==6 && job.timingDone()==3);
 job.select(true);
 job.tolerance={};job.tolerance.begin(job.planner.current);
 assert(job.timingTotal()==6 && job.timingDone()==4);
 assert(routeProgress()>before && routeProgress()<.95f);
 result.clear();pl->l.m_twoPlayerMode=false;pl->m_gameState.m_isDualMode=false;
 s.last={};
 for(int i=0;i<450;++i){
    int at=100+80*i+i%3*3;
    s.last.inputs.push_back({double(at),1,true,true});
    s.last.inputs.push_back({double(at+20+i%7),1,true,false});
 }
 int previousWrites=written, previousStarts=resets, steps=0;
 startRouteSearch(pl);
 while(result.empty() && steps<250000) {
    ++steps;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick>=36200) s.completed=true;
    stepRoute();
 }
 assert(written==previousWrites+1 && s.queue.size()==900 && resets-previousStarts==3603);
 for(size_t i=0;i<s.queue.size();++i) assert(s.queue[i].time==s.last.inputs[i].time && s.queue[i].down==s.last.inputs[i].down);
 std::cout<<steps<<" updates, "<<resets-previousStarts<<" trials"<<std::endl;
 puts("Section timing reuse and alternate channel passed");
 puts("Separate P1/P2 search and timing, dash, slope, teleport and divergent dual passed");
 result.clear();s.last={};pl->l.m_twoPlayerMode=false;pl->m_gameState.m_isDualMode=false;
 int courseStart=resets, savedBefore=written;
 startRouteSearch(pl);
 int courseSteps=0;
 int leads[]={61,95,34,76,121,53,20,86,113,48,99,37};
 while(result.empty() && ++courseSteps<2000000) {
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick%240==0 && s.tick<=2880) {
        int goal=s.tick-leads[s.tick/240-1];
        bool hit=false;
        for(auto e:s.queue) if(e.down && std::abs(e.time-goal)<=5) hit=true;
        if(!hit) {s.dead=true; s.deathTick=s.tick;}
    }
    if(s.tick>=3080)s.completed=true;
    stepRoute();
 }
 std::cout<<result<<" "<<courseSteps<<" updates, "<<resets-courseStart<<" trials"<<std::endl;
 assert(written==savedBefore+1);
 assert(resets-courseStart<800);
 assert(route::human(job.planner.current));
 for(int i=0;i<12;++i) {
    bool centered=false;
    for(auto const& e:s.queue)
        if(e.down && std::abs(e.time-((i+1)*240-leads[i]))<=3) centered=true;
    assert(centered);
 }
 puts("Verified export, checkpoint, no timeout and inconsistent finish passed");
}
'''
with tempfile.TemporaryDirectory() as d:
    path=Path(d)/"test.cpp"
    path.write_text(cpp)
    subprocess.run(["g++","-std=c++23","-D_GLIBCXX_ASSERTIONS","-Isrc",path,"-o",Path(d)/"test"],check=True)
    subprocess.run(["./test"],cwd=d,check=True)
