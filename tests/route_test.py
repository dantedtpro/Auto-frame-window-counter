"""Exercise the route controller with mock GD callbacks, no game or DLL required."""
from pathlib import Path
import tempfile,subprocess,os
h=Path("src/Session.hpp").read_text()
source=Path("src/Route.cpp").read_text().split("namespace afw {",1)[1]
codec=Path('src/Session.cpp').read_text()
encode=codec[codec.index("matjson::Value runJson"):codec.index("void save(GJGameLevel* level, Run const& run)")]
decode=codec[codec.index("Run parseRun(matjson::Value root)"):codec.index("std::string overlayText()")]
library=Path('src/Library.cpp').read_text()
library=library[library.index("bool useAnalysis"):library.rindex("} // namespace afw")]
library=library.replace('.isObject()', '.is_object()').replace('.isArray()', '.is_array()').replace('.isNumber()', '.is_number()').replace('.isBool()', '.is_boolean()')
library=library.replace('r["t"].asDouble().unwrapOr(-1.)','r.value("t",-1.)')
import re
decode=re.sub(r'([a-z]+)\["(\w+)"\]\.as\w+\(\)\.unwrapOr\(([^)]+)\)',r'\1.value("\2",\3)',decode)
decode=decode.replace('value("t",0)','value("t",0.)')
cpp='''#include <bits/stdc++.h>
#include <nlohmann/json.hpp>
#include "MacroParse.hpp"
#include "Pathfinder.hpp"
#include "Reach.hpp"
#include "RouteDNA.hpp"
#include "Framegaps.hpp"
namespace geode::log {template<class... T> void info(const char*,T const&...) {} template<class... T> void warn(const char*,T const&...) {}}
namespace afw {
'''+h[h.index("struct Input"):h.index("struct Result")]+'''
struct Result {double time,early,late;bool p1,down,stale;std::string tag;bool valid()const{return true;}};
struct PlayLayer;
bool rings=false;bool bench=false;int g1=55,g2=103,g3=151;
bool reachGeometry(PlayLayer*,reach::Field& f){
 if(rings){
    for(int tick:{55,109})reach::contact(f.cues,reach::Cue::Orb,f.start.x,0,1,10,tick-5,tick+5,-5,5);
    return true;
 }
 if(!bench)return false;
 f.start.half=12;
 f.boxes={{0,200,-100,-50,false,false},{0,200,50,100,false,false},
          {float(g1-1),float(g1+1),-50,-7,false,false},{float(g2-1),float(g2+1),7,50,false,false},{float(g3-1),float(g3+1),-50,-7,false,false}};
 return true;
}
bool learningAvailable(){return false;} void learningStart(){} void learningReset(){} void learningCommit(bool){}
void learningTick(PlayLayer*,int,bool){}
void rankGuides(std::vector<std::vector<int>>&){}
int learningCase=0;
std::vector<int> learnedSeed(std::vector<int> const& base,int tick,bool second){
    if(!learningCase || second || tick!=300)return {};
    dna::Context c{71,80,144,4,0,100,900,123,0,false};
    dna::Pattern p{c,{22,learningCase==1?87:65},true};
    learningCase=0;
    return dna::adapt(p,c,base);
}
struct CheckpointObject;
struct State {
 CheckpointObject* loadedCheckpoint=nullptr;
 Run last,analyzed,cur;
 bool temporary=false,wantTemporary=false;
 uint64_t gapKey=99,savedHash=100;
 std::filesystem::path latestRoute;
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
 bool m_isDead=false,m_wasTeleported=false,m_isOnSlope=false,m_wasOnSlope=false,m_isDashing=false;
 bool m_isRobot=false,m_isSpider=false,m_isBall=false,m_isBird=false,m_isUpsideDown=false;
 double m_yVelocity=0;float x=1,y=3;float getPositionX(){return x;}
 bool m_isOnGround=false,m_isShip=false,m_isDart=false,m_isSwing=false;float getPositionY(){return y;}};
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
 bool frozen=false;float getCurrentPercent(){return frozen?20.f:s.tick/5.f;}
 void loadFromCheckpoint(CheckpointObject*){++loaded;}
 CheckpointObject* createCheckpoint(){static CheckpointObject c;return &c;}
};
namespace tc { struct PlayerState{
 static PlayerState of(Player*){return {};}
 bool sameMode(Player*)const{return true;}
 void applyTo(Player*){}
}; }
bool extremeSetting=false;
struct Mod {static Mod* get(){static Mod mod;return &mod;} template<class T>T getSettingValue(const char* key){return std::string_view(key)=="pathfinder-extreme"?extremeSetting:true;}};
std::string result;
void stopBusy(const char* msg){result=msg;}
int directLoads=0;
void restart(){
 auto pl=PlayLayer::get();
 if(auto ptr=pl->checkpoints.stored) {
    if(++directLoads%2) {pl->loadFromCheckpoint(ptr);s.loadedCheckpoint=ptr;}
 }
 s.tick=0;s.next=0;s.dead=s.completed=false;++resets;}
namespace fmt {template<class...Args>std::string format(const char* f,Args...args){
 if(std::string_view(f).starts_with("Pathfinder-"))return "test.afw.json";
 return std::vformat(f,std::make_format_args(args...));}}
namespace matjson {constexpr int NO_INDENTATION=-1;using Value=nlohmann::json;}
int written=0;
'''+encode.replace("list.push(","list.push_back(")+decode+'''
std::filesystem::path saveDir(){return ".";}
std::string utf(std::filesystem::path p){return p.string();}
namespace utils::file {struct Status {bool isOk(){return true;}};
struct Data {matjson::Value j; explicit operator bool(){return !j.empty();} matjson::Value unwrap(){return j;}};
Data readJson(std::string p){std::ifstream in(p);matjson::Value j;in>>j;return {j};}
Status writeString(std::string p,std::string str){++written;std::ofstream(p)<<str;return {};}}
namespace fs=std::filesystem;
PlayLayer* activeLayer(){return PlayLayer::get();}
bool busy(){return false;}
void projClear(){s.gapKey=0;}
void parseResults(matjson::Value root){s.results.resize(root["results"].size());}
int slotWrites=0;bool useAnalysis(fs::path const&,bool=true);
void saveResults(PlayLayer::Level*){++slotWrites;}
void save(PlayLayer::Level*,Run const&){++slotWrites;}
bool selectVerifiedRoute(PlayLayer::Level*,Run const& run,std::string const&){s.last=run;return true;}
'''+library+source+''' 
int main(){
 using namespace afw;
 auto pl=PlayLayer::get();
 // Supply the physics callbacks for fixtures that advance in large batches.
 // Explicit trajectory fixtures already sample every command themselves.
 auto stepRoute=[&] {
    if(job.verify && !job.diverged) {
        auto first=job.verify==1?job.trace.size():job.compared;
        for(int tick=int(first);tick<s.tick && !job.diverged;++tick)sampleFlight(pl,tick);
    }
    afw::stepRoute();
 };
 startRouteSearch(pl);
 for(int i=0;i<256;++i)stepRoute();
 assert(job.trials==2 && !job.checkpoints && result.empty());
 for(int i=0;i<256;++i)stepRoute();
 assert(result.starts_with("Physics stopped"));
 result.clear();startRouteSearch(pl);
 for(int trial=0;trial<2;trial++) {
    s.tick=40; stepRoute();
    for(int j=0;j<256;j++)stepRoute();
 }
 assert(result.starts_with("Physics stopped") && job.trials==2);
 result.clear();startRouteSearch(pl);
 job.lastGain-=std::chrono::seconds(25); launchRoute(pl);
 assert(job.recovering && !job.anchorTick);
 job.lastGain-=std::chrono::seconds(66);
 assert(continueRouteSearch() && !result.empty() && !written);
 result.clear();startRouteSearch(pl);
 pl->frozen=true;
 s.tick=240;stepRoute();s.tick=14640;stepRoute();
 assert(!result.empty() && !written && job.lastProblem==14640);
 // A trapped guide must not consume the independent empty seed.
 result.clear();s.last.inputs={{20,1,true,true},{45,1,true,false}};
 startRouteSearch(pl);s.tick=240;s.next=2;stepRoute();
 s.tick=14640;stepRoute();
 assert(result.empty() && s.queue.empty() && job.trials==2 && !job.qualifying);
 result.clear();pl->l.m_twoPlayerMode=true;
 s.last.inputs.push_back({50,1,false,true});
 s.last.inputs.push_back({75,1,false,false});
 startRouteSearch(pl);s.tick=240;s.next=s.queue.size();stepRoute();
 s.tick=14640;stepRoute();
 assert(result.empty() && job.blankDualTried && s.queue.empty() && !job.qualifying);
 pl->l.m_twoPlayerMode=false;
 s.last={};pl->frozen=false;
 result.clear();startRouteSearch(pl);
 job.failures=4095;job.frontier=300;
 s.tick=296;pl->m_gameState.m_isDualMode=true;sampleFlight(pl,s.tick);
 s.tick=s.deathTick=300;routeCollision(true,8);
 assert(routeView().second && routeView().failed.count==1 && routeView().failedAt==300 && routeView().object==8);
 s.dead=true;stepRoute();pl->m_gameState.m_isDualMode=false;
 assert(!result.empty() && job.problemP2 && job.problemID==8 && job.lastProblem==300 && !written);
 result.clear();startRouteSearch(pl);
 job.planner.push({},120,false,0);
 job.pending=Job::Pending::Search;
 assert(continueRouteSearch() && !continueRouteSearch() && job.trials==2);
 result.clear();startRouteSearch(pl);
 for(int tick=4;tick<160;tick+=4){s.tick=tick;stepRoute();}
 assert(!job.trend.started && job.trend.estimate(20.)==0.);
 s.dead=true;s.deathTick=160;s.tick=160;stepRoute();
 assert(job.trend.started && !job.trend.advances);
 result.clear();startRouteSearch(pl);
 int full=0;
 for(int i=0;result.empty() && i<5000;++i){
    if(continueRouteSearch())continue;
    if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick==360){
        bool ok=false;
        for(auto e:s.queue) if(e.down && std::abs(e.time-330)<=6) ok=true;
        if(!ok){s.dead=true;s.deathTick=360;}
    }
    if(s.tick>=500) {s.completed=true; if(job.verify || job.qualifying){assert(!job.anchorTick); ++full;}}
    stepRoute();
 }
 assert(!pl->checkpoints.stored && directLoads==0 && loaded>0);
 assert(full==2 && loaded>0 && written==1 && result.starts_with("Verified"));
 assert(s.last.completed && s.last.imported && !s.last.inputs.empty());
 assert(s.latestRoute=="./importar/test.afw.json" && std::filesystem::exists(s.latestRoute));
 auto back=parseRun(utils::file::readJson(s.latestRoute.string()).unwrap());
 assert(back.completed && back.end==500 && back.inputs.size()==s.queue.size());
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
 assert(result.empty() && job.verify==1 && job.retries==1 && written==1);
 for(int end:{500,504}) {s.tick=end;s.next=2;s.completed=true;stepRoute();}
 assert(!job.verify && written==1);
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
    if(continueRouteSearch())continue;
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
    if(continueRouteSearch())continue;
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
    if(continueRouteSearch())continue;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(job.tolerance.active()) checked[job.second]=true;
    if(s.tick==160 || s.tick==260){
        bool second=s.tick==260;
        bool good=false;
        for(auto e:s.queue) if(e.p1!=second && e.down && std::abs(e.time-(s.tick-30))<=5)good=true;
        if(!good){routeCollision(second,8);s.dead=true;s.deathTick=s.tick;}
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
    if(continueRouteSearch())continue;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(job.tolerance.active()) checked[job.second]=true;
    if(s.tick==160 || s.tick==260){
        bool second=s.tick==260;
        bool good=false;
        for(auto e:s.queue) if(e.p1!=second && e.down && std::abs(e.time-(s.tick-30))<=5)good=true;
        if(!good){routeCollision(!second,8);s.dead=true;s.deathTick=s.tick;}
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
 for(int i=0;i<13;i++){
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
 auto expectedGuide=s.last.inputs;
 int previousWrites=written, previousStarts=resets, steps=0;
 startRouteSearch(pl);
 while(result.empty() && steps<250000) {
    ++steps;
    if(continueRouteSearch())continue;
    if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick>=36200) s.completed=true;
    stepRoute();
 }
 assert(written==previousWrites+1 && s.queue.size()==900 && resets-previousStarts==3602 && job.compared==36201);
 for(size_t i=0;i<s.queue.size();++i) assert(s.queue[i].time==expectedGuide[i].time && s.queue[i].down==expectedGuide[i].down);
 std::cout<<steps<<" updates, "<<resets-previousStarts<<" trials"<<std::endl;
 puts("Section timing reuse and alternate channel passed");
 puts("Separate P1/P2 search and timing, dash, slope, teleport and divergent dual passed");
 result.clear();s.last={};pl->l.m_twoPlayerMode=false;pl->m_gameState.m_isDualMode=false;
 int courseStart=resets, savedBefore=written;
 startRouteSearch(pl);
 int courseSteps=0;
 int leads[]={61,95,34,76,121,53,20,86,113,48,99,37};
 while(result.empty() && ++courseSteps<2000000) {
    if(continueRouteSearch())continue;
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
 auto original=s.latestRoute;
 auto native=utils::file::readJson(original.string()).unwrap();
 matjson::Value report;
 report["results"]={{{"t",100.},{"w",5.}}};
 report["macro"]=native;
 std::ofstream("legacy.json")<<report;
 assert(useAnalysis("legacy.json") && !s.last.inputs.empty() && s.results.size()==1 && !s.gapKey);
 auto id=gaps::identity(s.last);
 auto priorWrites=slotWrites;
 s.last={};s.results.clear();
 assert(useAnalysis("legacy.json",false) && s.last.imported && gaps::identity(s.last)==id &&
        s.results.size()==1 && priorWrites==slotWrites);
 report.erase("macro");report["sourceRun"]=native;
 std::ofstream("source.json")<<report;
 assert(useAnalysis("source.json") && id==gaps::identity(s.analyzed));
 report["sourceRun"]["inputs"][0].erase("t");
 std::ofstream("broken.json")<<report;
 assert(!useAnalysis("broken.json") && gaps::identity(s.last)==id && s.results.size()==1);
 puts("Analysis load, source fallback and malformed file preservation passed");
 // A long pit: the death is 600 ticks after the last usable ground.
 // Integrate a jump at 240 Hz. Timing is independent of render batches.
 result.clear();s.last={};s.analyzed={};s.results.clear();
 int beforePit=written, takeoff=0, batches=0;
 startRouteSearch(pl);job.checkpoints=false;
 while(result.empty() && ++batches<30000) {
    if(continueRouteSearch()) continue;
    if(!s.tick)takeoff=0;
    int group=job.verify==2?3:4;
    for(int i=0;i<group && !s.dead && !s.completed;++i) {
        ++s.tick;
        pl->a.m_isOnGround=!takeoff && s.tick<=180;
        sampleFlight(pl,s.tick-1);
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) {
            if(s.queue[s.next].down && pl->a.m_isOnGround) takeoff=s.tick;
            ++s.next;
        }
        int age=s.tick-takeoff;
        double y=takeoff?age*(100.-age)*.02:0.;
        if(s.tick==265 && y<12.)takeoff=0;
        if(s.tick==780 && !takeoff){s.dead=true;s.deathTick=s.tick;}
        if(s.tick==829)s.completed=true;
    }
    stepRoute();
 }
 assert(written==beforePit+1 && job.verify==2 && job.compared==830 && job.trials<30);
 std::cout<<"Long fall and 4 vs 3 ticks per update: "<<job.trials<<" trials"<<std::endl;
 // A real intermediate divergence still fails even if the end matches.
 job.verify=2;job.compared=0;job.diverged=false;
 pl->a.m_isOnGround=true;pl->a.m_yVelocity=1;
 sampleFlight(pl,0);assert(job.diverged);
 pl->a.m_isOnGround=false;pl->a.m_yVelocity=0;
 s.last={};s.analyzed={};
 for(int i=0;i<6;++i){
    result.clear();s.last={};
    int goal=166+11*i,up=231+9*i,prior=written;
    startRouteSearch(pl);
    int count=0;
    while(result.empty() && ++count<350000){
        if(continueRouteSearch())continue;
        if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
        s.tick+=4;
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
        if(s.tick==300 && (s.next<2 || std::abs(s.queue[0].time-goal)>2 ||
              std::abs(s.queue[1].time-up)>2)){
            s.dead=true;s.deathTick=s.tick;
        }
        if(s.tick>=412)s.completed=true;
        stepRoute();
    }
    std::cout<<"Paired gate "<<i<<" "<<result<<" trials "<<job.trials<<std::endl;
    assert(written==prior+1 && job.verify==2);
    assert(s.queue[0].time==goal && s.queue[1].time==up);
 }
 // Deterministic, unseeded gates. The controller never receives the
 // hidden times. Count the complete verification pair for each export.
 for(int radius:{2,1}){
    extremeSetting=radius==1;
    long long work=0,totalTrials=0;int solved=0;
    std::mt19937 rng(149);
    for(int i=0;i<40;++i){
    result.clear();s.last={};
    int goal=156+rng()%62,up=goal+12+rng()%65,prior=written;
    startRouteSearch(pl);
    int count=0;
    while(result.empty() && ++count<450000){
        if(continueRouteSearch())continue;
        if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
        s.tick+=4;
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
        if(s.tick==300 && (s.next<2 || std::abs(s.queue[0].time-goal)>radius ||
              std::abs(s.queue[1].time-up)>radius)){
            s.dead=true;s.deathTick=s.tick;
        }
        if(s.tick>=412)s.completed=true;
        stepRoute();
    }

    if(written==prior+1){assert(job.verify==2 && s.queue[0].time==goal && s.queue[1].time==up);++solved;}
    work+=job.simulated;totalTrials+=job.trials;
 }
 assert(solved==40);
 std::cout<<"Blind gates: radius "<<radius<<" solved "<<solved<<" / 40 trials "<<totalTrials<<" ticks "<<work<<std::endl;
 }
 extremeSetting=false;
 // Delayed collision 181 ticks after the required press. Merely
 // reaching 144 ticks would accept a centre on the edge of the window.
 result.clear();s.last={};s.analyzed={};
 int delayed=written;
 startRouteSearch(pl);
 for(int step=0;result.empty() && step<450000;++step) {
    if(continueRouteSearch())continue;
    if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
    if(s.tick==300 && (s.next<2 || std::abs(s.queue[0].time-119)>2 ||
                         std::abs(s.queue[1].time-210)>2)) {
        s.dead=true;s.deathTick=300;
    }
    if(s.tick==412)s.completed=true;
    stepRoute();
 }
 assert(written==delayed+1 && job.verify==2 && s.queue[0].time==119 && s.queue[1].time==210);
 // Continuous paired windows. The test counts a gate only when the
 // same hold hits both sides. It never supplies the search a macro.
 result.clear();s.last={};s.analyzed={};
 int gateWrites=written;
 int targets[][2]={{131,71},{84,43},{128,68},{93,36},{129,73},{85,40},{135,72},{89,38}};
 startRouteSearch(pl);
 int multi=0;
 while(result.empty() && ++multi<2500000) {
    if(continueRouteSearch()) continue;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick%240==0 && s.tick<=1920){
        auto const& offset=targets[s.tick/240-1];
        bool valid=false;
        for(size_t k=0;k+1<s.next;k+=2) {
            if(std::abs(s.tick-s.queue[k].time-offset[0])<=3 &&
               std::abs(s.tick-s.queue[k+1].time-offset[1])<=3)valid=true;
        }
        if(!valid){s.dead=true;s.deathTick=s.tick;}
    }
    if(s.tick>=2120)s.completed=true;
    stepRoute();
 }
 std::cout<<"Eight paired gates "<<result<<" trials "<<job.trials<<" progress "<<job.frontier<<" updates "<<multi<<std::endl;
 assert(written==gateWrites+1 && job.verify==2);
 // Two distinct taps less than 32 ticks apart, no guide.
 result.clear();s.last={};s.analyzed={};
 int oldWrites=written;
 startRouteSearch(pl);
 int frames=0;
 while(result.empty() && ++frames<350000) {
    if(continueRouteSearch())continue;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
    if(s.tick==300 && (s.next<3 || std::abs(s.queue[0].time-214)>3 ||
            std::abs(s.queue[2].time-237)>3)){
        s.dead=true;s.deathTick=s.tick;
    }
    if(s.tick>=480) s.completed=true;
    stepRoute();
 }
 std::cout<<"Rapid pair "<<result<<" trials "<<job.trials<<std::endl;
 assert(written==oldWrites+1 && job.verify==2 && s.queue.size()>=3);
 assert(std::abs(s.queue[0].time-214)<=1 && std::abs(s.queue[2].time-237)<=1);
 // Reproduce the reported tick and type, not the unknown level geometry.
 // A constant collision provides no lead until both presses are present.
 for(int impossible:{0,1}) {
    result.clear();s.last={};s.analyzed={};
    int before=written;
    startRouteSearch(pl);
    bool recovered=false;
    int count=0;
    while(result.empty() && ++count<350000) {
        if(continueRouteSearch()) continue;
        recovered |= job.planner.rescueStep>0;
        int prev=s.tick;
        s.tick+=4;
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
        if(prev<221 && s.tick>=221) {
            bool ok=s.next>=3 && std::abs(s.queue[0].time-13)<=3 &&
                std::abs(s.queue[2].time-153)<=3;
            if(impossible || !ok) {
                s.tick=s.deathTick=221;s.dead=true;routeCollision(false,216);
            }
        }
        if(s.tick>=400)s.completed=true;
        stepRoute();
    }
    std::cout<<"Tick 221, P1/type 216: "<<job.trials<<" trials, saved "<<written-before<<std::endl;
    assert(!result.empty() && recovered && written-before==1-impossible);
    if(impossible)assert(job.problemID==216 && job.lastProblem==221 && !job.problemP2);
    else assert(job.verify==2);
 }

 // Neither isolated edit improves the tick. The collision report names
 // only P1. Both players must press in the same narrow interval.
 result.clear();s.last={};s.analyzed={};
 pl->l.m_twoPlayerMode=true;pl->m_gameState.m_isDualMode=true;
 int beforePair=written;
 startRouteSearch(pl);
 for(int n=0;n<250000 && result.empty();++n){
    if(continueRouteSearch())continue;
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
    if(s.tick==240){
       bool ok[2]{};
       for(auto const& e:s.queue) if(e.down && std::abs(e.time-122)<=3) ok[e.p1]=true;
       if(!ok[0] || !ok[1]){routeCollision(false,8);s.dead=true;s.deathTick=240;}
    }
    if(s.tick>=440)s.completed=true;
    stepRoute();
 }
 std::cout<<"Simultaneous dual "<<result<<" trials "<<job.trials<<std::endl;
 assert(written==beforePair+1 && job.verify==2);
 pl->l.m_twoPlayerMode=false;pl->m_gameState.m_isDualMode=false;

 // Real proposal entry point. Reject a context match with a lethal release.
 for(int learning:{0,1,2}) {
    result.clear();s.last={};s.analyzed={};learningCase=learning;
    int before=written;
    auto benchStart=std::chrono::steady_clock::now();
    startRouteSearch(pl);
    for(int n=0;n<350000 && result.empty();++n) {
        if(continueRouteSearch())continue;
        if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
        s.tick+=4;
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
        if(s.tick==300 && (s.next<2 || std::abs(s.queue[0].time-166)>2 ||
              std::abs(s.queue[1].time-231)>2)){s.dead=true;s.deathTick=300;}
        if(s.tick>=480)s.completed=true;
        stepRoute();
    }
    assert(written==before+1 && job.verify==2 && s.queue[1].time==231);
    assert(job.compared==481 && job.finishTick==480);
    if(learning==1)assert(job.reusedProof && job.trials==12);
    std::cout<<"DNA case "<<learning<<" verified in "<<job.trials<<" trials, "<<job.simulated<<" ticks, "
        <<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-benchStart).count()
        <<" mock ms"<<std::endl;
 }

 // Deliberate one-tick verification mismatch, followed by two clean runs.
 result.clear();s.last={};s.analyzed={};s.last.imported=true;
 s.last.inputs={{100,1,true,true},{140,1,true,false}};
 extremeSetting=true;startRouteSearch(pl);
 assert(job.extreme && job.planner.current==route::Events({100,140}));
 assert(std::find(job.seeds.begin(),job.seeds.end(),route::Events{99,139})!=job.seeds.end());
 assert(std::find(job.seeds.begin(),job.seeds.end(),route::Events{101,141})!=job.seeds.end());
 oldWrites=written;bool transient=false;
 for(int trial=0;trial<12 && result.empty();++trial){
    assert(routeStatus().contains("ETA"));
    if(job.tolerance.active())assert(job.tolerance.variant>=2);
    int finish=500;
    if(job.verify==2 && !transient){finish=501;transient=true;}
    if(job.verify || job.qualifying)for(int j=0;j<finish;++j)sampleFlight(pl,j);
    s.tick=finish;s.next=s.queue.size();s.completed=true;stepRoute();
    if(transient && job.verify==1)assert(written==oldWrites);
 }
 assert(transient && written==oldWrites+1 && job.compared==501 && job.retries==1);
 puts("One-tick mismatch recovered only after a fresh pair");
 job.verify=1;job.trace.clear();job.diverged=false;
 sampleFlight(pl,0);sampleFlight(pl,2);assert(job.diverged && job.mismatchTick==2);
 // An anchor that completes before delivering the shifted input must
 // be retried from spawn before blaming the guide.
 result.clear();s.last={};s.analyzed={};startRouteSearch(pl);
 job.tolerance.begin({100,120});
 job.planner.current={100,120};checkTiming(pl);
 job.anchorTick=64;s.tick=90;s.completed=true;s.next=0;
 stepRoute();
 assert(!job.anchorTick && job.tolerance.active() && !job.tolerance.variant && !job.repairTick);
 // A long approach must include an observed obstacle in the horizon.
 route::Tolerance extended;
 extended.begin({119,210},true);
 assert(extended.until()==263);
 extended.passed=2;
 extended.begin({119,210},true,{300});
 assert(extended.index==0 && extended.until()==300);
 // Additional update commands must not change the terminal sample.
 result.clear();s.last={};s.analyzed={};startRouteSearch(pl);
 job.verify=1;job.trace.clear();s.tick=0;captureRouteFinish(pl);
 assert(job.trace.size()==1);
 pl->a.m_yVelocity=5;captureRouteFinish(pl);
 assert(job.trace.size()==1 && !job.diverged);
 pl->a.m_yVelocity=0;
 // A later obstacle in the same update must not invalidate the
 // 144-tick test. A collision ON the inclusive boundary must reject it.
 for(int delta:{1,0}){
    result.clear();s.last={};s.analyzed={};startRouteSearch(pl);
    job.tolerance.begin({100,120});
    job.planner.current={100,120};checkTiming(pl);
    s.tick=248;s.next=2;s.dead=true;s.deathTick=244+delta;
    stepRoute();
    if(delta)assert(job.tolerance.active() && job.tolerance.variant==1);
    else assert(!job.tolerance.active() && job.repairTick==100);
 }
 // Retain every downstream input after a one-tick error in a real guide
 // shape. Fail the first pulse, accept a repaired center and its two sides.
 result.clear();s.last={};s.analyzed={};s.last.imported=true;
 s.last.inputs={{100,1,true,true},{140,1,true,false},{308,1,true,true},{363,1,true,false}};
 oldWrites=written;extremeSetting=true;startRouteSearch(pl);
 bool repaired=false;
 for(int i=0;i<10000 && result.empty();++i) {
    if(continueRouteSearch())continue;
    if(job.qualifying || job.verify)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
    if(job.repairing) {
       repaired=true;
       assert(s.queue.size()==4 && s.queue[2].time==308 && s.queue[3].time==363);
    }
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
    if(s.tick==120 && (s.queue.empty() || std::abs(s.queue[0].time-102)>1)){
        s.dead=true;s.deathTick=120;
    }
    if(s.tick==500)s.completed=true;
    stepRoute();
 }
 assert(repaired && written==oldWrites+1 && s.queue[0].time==102 && s.queue[3].time==363);
 // Compromised records never renumber the following clean press.
 auto dirty=s.last;
 dirty.inputs.insert(dirty.inputs.begin()+1,Input{110,1,true,true});
 assert(seed(dirty,false)==route::Events({102,140,308,363}));
 // Diagnostic lane, input, phase and motion fields.
 job.verify=2;job.trace={{0,false,Motion{},Motion{}}};job.compared=0;job.diverged=false;
 sampleFlight(pl,0);assert(job.diverged && job.mismatch.contains("gravity"));
 job.problem("Verification replay diverged",320);
 assert(diagnosis().contains("Verification 2") && diagnosis().contains("P1 #2 press"));
 // A repaired independent lane must restore the original partner.
 clearRoute();job.independent=true;job.planner.current={90,130,270,300};
 job.partner.current={40,75,289,321};job.select(true);
 scheduleRepair(0,1);
 job.partner.current={21,30};nextRoute(pl);
 assert(job.repairing && job.second && job.partner.current==route::Events({90,130,270,300}));
 assert(job.planner.current==route::Events({41,75,289,321}));
 clearRoute();job.independent=job.extreme=true;job.pairTick=240;
 assert(job.pairedInput() && (240-job.planner.current[0])%3==2 && (240-job.partner.current[0])%3==2);
 puts("Local repair with retained suffix, dual partner and trace diagnostics passed");
 extremeSetting=false;
 // Independent collision loop, native controller including both verification
 // runs and actual JSON roundtrip. No guide, no checkpoint loads.
 // Both rings are checked at one delayed gate. No geometric obstacles,
 // guide or practice states. Exercise the actual asynchronous handoff.
 rings=true;s.last={};s.analyzed={};result.clear();extremeSetting=true;oldWrites=written;
 startRouteSearch(pl);job.checkpoints=false;
 for(int n=0;n<30000 && result.empty();++n){
    if(continueRouteSearch())continue;
    pl->a.x=s.tick;pl->a.y=0;sampleFlight(pl,s.tick);
    if(job.portfolio.work && s.tick==6 && job.trials==1)
       for(int i=0;i<5000 && job.portfolio.work->done!=2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ++s.tick;pl->a.x=s.tick;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
    if(s.tick==142 && (s.next<4 || std::abs(s.queue[0].time-55)>1 || std::abs(s.queue[2].time-109)>1)){
        s.dead=true;s.deathTick=s.tick;
    }
    if(s.tick>=180)s.completed=true;
    stepRoute();
 }
 std::cout<<"Double orb "<<result<<" trials "<<job.trials<<" ticks "<<job.simulated<<std::endl;
 assert(written==oldWrites+1 && job.verify==2 && job.portfolio.uses[reach::ContactInput]>0);
 rings=false;
 clearRoute();job.reachedFinish=job.everFinished=true;
 job.seeds.push_back({33,60});
 nextRoute(pl);
 assert(!job.reachedFinish && job.everFinished && !job.repairing);
 std::mt19937 terrain(4829);
 int solved[2]{},faster=0;
 long long cost[2]{},sharedCost[2]{};
 for(int test=0;test<13;++test){
 if(test){g1=47+int(terrain()%13);g2=98+int(terrain()%13);g3=145+int(terrain()%13);}
 int work[2]{};
 for(bool enable:{false,true}){
   bench=enable;pl->a.m_isDart=true;
   s.last={};s.analyzed={};result.clear();extremeSetting=true;oldWrites=written;
   startRouteSearch(pl);job.checkpoints=false;
   bool down=false;int y=0;
   for(int cmd=0;cmd<400000 && result.empty();++cmd) {
     if(continueRouteSearch())continue;
     if(s.tick==0){y=0;down=false;}
     pl->a.x=s.tick;pl->a.y=y;
     sampleFlight(pl,s.tick);
     if(job.portfolio.work && job.portfolio.scans==0 && s.tick==6 && job.trials==1)
       for(int i=0;i<5000 && job.portfolio.work->done!=2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
     ++s.tick;
     while(s.next<s.queue.size()&&s.queue[s.next].time<=s.tick)down=s.queue[s.next++].down;
     y+=down?1:-1;
     pl->a.x=s.tick;pl->a.y=y;
     auto gate=[&](int x){return std::abs(s.tick-x)<=13;};
     if(std::abs(y)>38 || ((gate(g1)||gate(g3)) && y<5) || (gate(g2)&&y>-5)){
        s.dead=true;s.deathTick=s.tick;
     } else if(s.tick>=188)s.completed=true;
     stepRoute();
   }
   auto& port=job.portfolio;
   int proposed=std::accumulate(std::begin(port.uses),std::end(port.uses),0);
   std::cout<<"Wave corridor portfolio="<<enable<<" suggestions "<<proposed<<" trials "<<job.trials<<" ticks "<<job.simulated<<" "<<result<<std::endl;
   if(enable && !test)assert(proposed>0 && written==oldWrites+1 && job.compared==189);
   if(written==oldWrites)std::cout<<"Unresolved gates "<<g1<<" "<<g2<<" "<<g3<<std::endl;
   cost[enable]+=job.simulated;
   if(written==oldWrites+1) {
     assert(job.compared==189);++solved[enable];work[enable]=job.simulated;
   }
   clearRoute();
 }
 if(work[0] && work[1]){
     sharedCost[0]+=work[0];sharedCost[1]+=work[1];faster+=work[1]<work[0];
 }
 }
 std::cout<<"13 wave corridors before/after: clears "<<solved[0]<<"/"<<solved[1]<<" total "<<cost[0]<<"/"<<cost[1]<<" common "<<sharedCost[0]<<"/"<<sharedCost[1]<<" faster "<<faster<<std::endl;
 bench=false;pl->a.x=1;pl->a.y=3;pl->a.m_isDart=false;
 for(bool tightPress:{false,true}) for(bool narrowMode:{false,true})if(std::filesystem::exists("timeline.txt")) {
    extremeSetting=narrowMode;
    // Synthetic timing gate only. No actual level geometry is present.
    result.clear();s.last={};s.analyzed={};
    s.last.imported=true;std::ifstream file("timeline.txt");int atTime;
 std::ifstream binary("input.gdr",std::ios::binary);
 std::vector<uint8_t> packet((std::istreambuf_iterator<char>(binary)),{});
 auto decoded=macro::parse(packet,"kocmoc.gdr");
 assert(macro::timeline(decoded,0));
 for(auto const& a:decoded.actions) {
    assert((file>>atTime) && a.frame==atTime && a.button==1 && !a.p2 && a.down==(s.last.inputs.size()%2==0));
    s.last.inputs.push_back({a.frame,a.button,!a.p2,a.down});
 }
 assert(s.last.inputs.size()==488);
 auto originalGuide=s.last.inputs;
 auto fixed=route::pressGuide(seed(s.last,false));
 assert(fixed.size()==488 && route::human(fixed));
 std::cout<<"Press-preserving guide edges "<<fixed.size()<<std::endl;
 oldWrites=written;
 startRouteSearch(pl);
 frames=0;
 while(result.empty() && ++frames<250000) {
    if(continueRouteSearch())continue;
    if(job.verify || job.qualifying)for(int j=0;j<4;++j)sampleFlight(pl,s.tick+j);
    s.tick+=4;
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick){
       int i=s.next++;
       int limit=tightPress?(i%2?8:(narrowMode?1:2)):5;
       if(i>=488 || std::abs(s.queue[i].time-originalGuide[i].time)>limit || s.queue[i].down!=originalGuide[i].down){s.dead=true;s.deathTick=s.tick;break;}
    }
    if(s.tick>=19400){
       if(s.next==488) s.completed=true;
       else {s.dead=true;s.deathTick=s.tick;}
    }
    stepRoute();
 }
 std::cout<<"GDR timeline mock tight="<<tightPress<<" extreme="<<extremeSetting<<" "<<result<<" trials "<<job.trials<<" ticks "<<job.simulated<<" compared "<<job.compared<<" inputs "<<s.queue.size()<<std::endl;
 assert(written==oldWrites+1 && job.verify==2 && s.queue.size()==488);

    assert(job.compared==19401);
    for(size_t k=0;k<fixed.size();k+=2)assert(fixed[k]==originalGuide[k].time);
    if(narrowMode && !tightPress)assert(job.simulated<214956);
    if(!narrowMode && !tightPress)assert(job.simulated<371956);
    if(tightPress)for(size_t k=0;k<fixed.size();k+=2)assert(s.queue[k].time==originalGuide[k].time);

 }

}
'''
with tempfile.TemporaryDirectory() as d:
    if source_file:=os.environ.get("AFWC_KOCMOC_GDR"):
        import msgpack
        (Path(d)/"input.gdr").write_bytes(Path(source_file).read_bytes())
        run=msgpack.unpackb(Path(source_file).read_bytes())
        inputs=run["inputs"]
        assert len(inputs)==488 and run["framerate"]==240
        assert all(e["btn"]==1 and not e["2p"] and e["down"]==(i%2==0) for i,e in enumerate(inputs))
        (Path(d)/"timeline.txt").write_text(" ".join(str(e["frame"]+1) for e in inputs))
    path=Path(d)/"test.cpp"
    path.write_text(cpp)
    subprocess.run(["g++","-std=c++23","-D_GLIBCXX_ASSERTIONS","-Isrc",path,"-o",Path(d)/"test"],check=True)
    subprocess.run(["./test"],cwd=d,check=True)
