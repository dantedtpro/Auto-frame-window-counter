"""Run the production destroyPlayer hook with native confirmation stubbed."""
from pathlib import Path
import tempfile, subprocess
hooks=Path("src/Hooks.cpp").read_text()
start=hooks.index("    void destroyPlayer(PlayerObject*")
hook=hooks[start:hooks.index("    // The normal end sequence",start)]
guards=[line.split(';',1)[1].split(') afw::',1)[0] for line in hooks.splitlines()
        if 'if(auto pl=PlayLayer::get();' in line and 'afw::learning' in line]
assert len(guards)==2
cpp=r'''
#include "Skill.hpp"
#include <cassert>
struct GameObject{int m_objectID=8;};
struct PlayerObject{bool m_isDead=false;};
struct GJBaseGameLayer{};
struct PlayLayer:GJBaseGameLayer{
 PlayerObject p1,p2,*m_player1=&p1,*m_player2=&p2;
 GameObject* m_anticheatSpike=nullptr;
 struct {bool m_isDualMode=true;} m_gameState;
 bool m_isPracticeMode=false,lethal=true;
 float getCurrentPercent(){return 20.5f;}
 void destroyPlayer(PlayerObject* player,GameObject* o){
    if(o)o->m_objectID=0;
    if(lethal)player->m_isDead=true;
 }
};
namespace afw {
 enum class Mode {Record,Analyze};
 constexpr int routePhase=11;
 struct State{ bool completed=false;
    bool resetting=false,dead=false,full=false;
    int phase=0,tick=133,deathTick=0,introLeft=0;
    double deathPercent=0;
    Mode mode=Mode::Record;
 } s;
 State& state(){return s;}
 bool nerfSandbox=false;
 bool busy(){return s.mode!=Mode::Record;}
 int count=0;skill::Impact logged;
 void routeCollision(bool,int){}
 void closeAttempt(bool){}
 skill::Impact captureImpact(PlayLayer*,GameObject* o,int p,double percent){
    skill::Impact hit;hit.player=p;hit.percent=percent;hit.type=o?o->m_objectID:0;return hit;
 }
 void deathReport(bool died,skill::Impact hit){assert(died);logged=hit;count++;}
}
// Geode's modified base and PlayLayer are sibling types.
struct BaseHook:GJBaseGameLayer {
 bool check(PlayLayer* pl){return (''' + guards[0] + ''') && (''' + guards[1] + r''');}
};
struct Layer:PlayLayer{
''' +hook+r'''
};
int main(){
 using namespace afw;
 Layer l;GameObject o;BaseHook other;assert(!other.check(&l) && !other.check(nullptr));
 l.lethal=false;l.destroyPlayer(l.m_player1,&o);assert(count==0);
 o.m_objectID=8;l.lethal=true;l.destroyPlayer(l.m_player2,&o);
 assert(count==1 && logged.type==8 && logged.player==2 && logged.percent==20.5);
 l.destroyPlayer(l.m_player1,nullptr);assert(count==1);
 s={};s.mode=Mode::Analyze;s.phase=routePhase;s.completed=true;
 l.destroyPlayer(l.m_player1,&o);assert(!s.dead && count==1);
 for(int i=0;i<3;i++) {
    Layer test;s={};test.m_isPracticeMode=i==0;s.resetting=i==1;
    if(i==2)s.mode=Mode::Analyze;
    test.destroyPlayer(test.m_player1,&o);assert(count==1);
 }
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/"impact.cpp"
    f.write_text(cpp)
    subprocess.run(["g++","-std=c++23","-Isrc",f,"-o",d+"/test"],check=True)
    subprocess.run([d+"/test"],check=True)
