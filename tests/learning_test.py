"""Production learning bridge with fake game objects and real file I/O."""
from pathlib import Path
import subprocess,tempfile
cpp=r'''
#include <bits/stdc++.h>
#include "Framegaps.hpp"
#include "Learning.hpp"
#include "RouteDNA.hpp"
#include "History.hpp"
#include "Probability.hpp"
#include "SkillLog.hpp"
namespace fmt {using std::format;}
struct Rect{struct{float x=0,y=0;} origin;struct{float width=30,height=30;} size;};
enum class GameObjectType{Hazard,Decoration,Ring};
struct GameObject{
    float x=90,y=10,rotation=0;
    int m_objectID=8,m_groupCount=0;
    GameObjectType m_objectType=GameObjectType::Hazard;
    bool m_isNoTouch=false,m_isTrigger=false,m_isSpawnOrderTrigger=false;
    int getScaleX(){return 1;}int getScaleY(){return 1;}
    float getPositionX(){return x;} float getPositionY(){return y;}
    float getRotation(){return rotation;}float getRotationX(){return rotation;}float getRotationY(){return rotation;}
    bool isFlipX(){return false;}bool isFlipY(){return false;}
    Rect getObjectRect(){Rect r;r.origin.x=x;r.origin.y=y;return r;}
};
struct PlayerObject:GameObject{
    bool m_isShip=false,m_isBall=false,m_isBird=false,m_isDart=true,m_isRobot=false,m_isSpider=false,
        m_isSwing=false,m_wasTeleported=false,m_isDashing=false,m_isOnGround=false,m_isOnSlope=false,m_isUpsideDown=false;
    float m_vehicleSize=1,m_gravity=1,m_yVelocity=0;
};
struct PlayLayer{
    GameObject* m_objectLayer=nullptr;
    struct Objects{GameObject o;unsigned count(){return 1;}GameObject* objectAtIndex(unsigned){return &o;}} objs,*m_objects=&objs;
    PlayerObject a,b,*m_player1=&a,*m_player2=&b;
    struct {bool m_isDualMode=false;} m_gameState;
    struct Level{bool m_twoPlayerMode=false;std::string m_levelString="a";std::optional<int> m_levelID=1;} level,*m_level=&level;
};
namespace afw {
struct Input {double time;int button;bool p1,down;};
struct Result {std::string tag;bool extra=false,routeChanged=false,holdChanged=false;double time=0;bool down=true;int mode=4,button=1;bool stale=false,p1=true;bool valid()const{return true;} skill::Data personal;};
bool busy(){return false;}
struct State{
    uint64_t skillEpoch=1,skillRevision=21;
    struct Run{std::vector<Input> inputs;int end=100;} analyzed;
    bool completed=true,dead=false,mapsOutdated=false,temporary=false;
    std::size_t next=4;
    std::vector<Result> results;
    std::vector<Input> pending[2],queue={{36,1,true,true},{50,1,true,false},{89,1,true,true},{111,1,true,false}};
};
State& state(){static State s;return s;}
std::filesystem::path saveDir(){return ".";}
}
''' + Path("src/Learning.cpp").read_text().split("using namespace geode::prelude;")[1]+r'''
int main(int argc,char**){
 using namespace afw;
 PlayLayer pl;
 if(argc==2){pl.level.m_levelID=2;state().skillRevision=22;}
 learningOpen(&pl);learningIndex(&pl);
 reach::Field view;view.start.vx=1;
 assert(reachGeometry(&pl,view) && view.boxes.size()==1 && !view.boxes[0].uncertain);
 pl.objs.o.rotation=90;view.boxes.clear();assert(reachGeometry(&pl,view) && view.boxes[0].uncertain);
 pl.objs.o.rotation=0;
 pl.objs.o.m_objectID=36;pl.objs.o.m_objectType=GameObjectType::Ring;
 view.boxes.clear();view.cues.clear();
 assert(reachGeometry(&pl,view) && view.boxes.empty() && view.cues.size()==1 && view.cues.front().center==105);
 pl.objs.o.m_objectID=8;pl.objs.o.m_objectType=GameObjectType::Hazard;
 auto hit=captureImpact(&pl,&pl.objs.o,2,21.8);
 assert(hit.slot==0 && hit.type==8 && hit.player==2 && hit.w==30 && hit.percent==21.8);
 assert(captureImpact(&pl,nullptr,1,110.).slot==-1);
 GameObject clone;
 assert(captureImpact(&pl,&clone,1,10.).slot==-1);
 auto run=[&]{
   learningStart();learningReset();
   for(int t=0;t<=65;++t){pl.a.x=float(t);learningTick(&pl,t);}
 };
 run();
 if(argc==1){
    state().dead=true;learningCommit(false);
    state().dead=false;learningCommit(false);learningCommit(true);
 }
 for(int i=0;i<500;++i){
    auto b=storage().published.load();
    if(b && b->count)break;
    std::this_thread::sleep_for(std::chrono::milliseconds(4));
 }
 run();assert(learningAvailable());
 auto e=learnedSeed({},65,false);
 assert(e==std::vector<int>({36,50,89,111}));
 assert(learnedSeed({},65,false).empty());
 assert(!world.motifs.empty());
 for(auto& c:world.trace)c.geometry=0;
 learningStart();assert(learnedSeed({},65,false)==e);

 // Paired Train Odds must change guide priority and preserve the baseline.
 for(int k=0;k<2;++k) {
    Result r;r.time=k?50:36;r.down=!k;r.personal.main.ok={0};
    for(unsigned i=1;i<=12;++i)r.personal.observe({i,1.,false});
    state().results.push_back(r);
 }
 learningStart();
 std::vector<route::Events> guides={{},{35,49},{36,50}};
 rankGuides(guides);
 assert(guides.back()==route::Events({35,49}) && guides.front().empty());
 assert(world.scores.size()==2);
 assert(localFit({35,49,77},0,false)==0.);
 assert(localFit({35,49},0,false,3)==0.);
 state().results.back().personal.samples.resize(7);
 learningStart();assert(localFit({35,49},0,false)==0.);
 learningStart();assert(world.scores.empty());
 pl.objs.o.rotation=45;run();assert(learnedSeed({},65,false).empty());
 pl.objs.o.rotation=0;pl.a.m_isUpsideDown=true;run();assert(learnedSeed({},65,false).empty());
}
'''
with tempfile.TemporaryDirectory() as d:
 f=Path(d)/"bridge.cpp"
 f.write_text(cpp)
 subprocess.run(["g++","-std=c++23","-O2","-pthread","-Isrc",str(f),"-o",d+"/test"],check=True)
 subprocess.run([d+"/test"],cwd=d,check=True)
 files=list(Path(d).rglob("*.dna"))
 assert len(files)==2
 subprocess.run([d+"/test","reload"],cwd=d,check=True)
