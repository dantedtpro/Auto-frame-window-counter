"""Run from repository root with Python 3 and g++ 13+. Artificial outcomes, no GD physics."""
from pathlib import Path
import tempfile, subprocess
fast=Path("src/Fast.cpp").read_text().split("namespace afw {",1)[1]
h=Path('src/Session.hpp').read_text()
s=Path('src/Session.cpp').read_text()
def cut(t,a,b):return t[t.index(a):t.index(b,t.index(a))]
t='''#include <bits/stdc++.h>
#include "AnalysisPlan.hpp"
#include "TrialCache.hpp"
#include "Optimizer.hpp"
#include "Framegaps.hpp"
#include "Analyzer.hpp"
#include "Notes.hpp"
#include "Coach.hpp"
#include "Diff.hpp"
namespace cocos2d {struct CCPoint{float x,y;};}
struct StartPosObject{};
struct CheckpointObject{};
struct GJBaseGameLayer{};
namespace afw {
'''+cut(h,'struct Input','// Geode 6')+cut(h,'enum class Mode','State& state();')+'''
State st;
State& state(){return st;}
struct Mod {
 static Mod* get(){static Mod m;return &m;}
 template<class T> T getSettingValue(std::string key){
 if constexpr(std::is_same_v<T,std::string>) return key=="precision"?"Max":"Off";
 else return key=="find-extra" || key=="weird-patterns" || key=="until-next" ? 1 : key=="margin-frames"?15:key=="survive-frames"?120:key=="cbf-up-to"?2:0;
 }
};
int measureLimit(){return 12;}
using cocos2d::CCPoint;
template<class T> using Ref=T*;
struct PlayerObject {
    double m_yVelocity=0;
    bool m_isUpsideDown=false,m_isShip=false,m_isDart=false,m_isRobot=false,m_isSwing=false,
         m_isBird=false,m_isBall=false,m_isSpider=false,m_isOnGround=false,m_jumpBuffered=false;
    float m_vehicleSize=1;
    CCPoint getPosition(){return {float(st.tick),1};}
};
namespace tc {struct PlayerState{
    static PlayerState of(PlayerObject*){return {};}
    bool sameMode(PlayerObject*){return true;}
    void applyTo(PlayerObject*){}
};}
struct PlayLayer {
    struct Objects {void addObject(CheckpointObject*){} void removeAllObjects(){}} objs,*m_checkpointArray=&objs;
    struct Game {bool m_isDualMode=false;} m_gameState;
    PlayerObject p1,p2,*m_player1=&p1,*m_player2=&p2;
    static PlayLayer* get(){static PlayLayer play; return &play;}
    CheckpointObject* createCheckpoint(){static CheckpointObject obj; return &obj;}
    void loadFromCheckpoint(CheckpointObject* c){st.loadedCheckpoint=c;}
};
PlayLayer* activeLayer(){return PlayLayer::get();}
void restart(){st.dead=st.completed=st.converged=false;st.tick=st.next=0;}
'''+fast+'''
namespace afw {
bool inEditor(){return false;}
bool needReference(){return true;}
void projEnd(bool){}
void checkStep(bool){}
void repairStep(bool){}
void stopBusy(const char*){abort();}
bool truncateAt(int){abort();}
void finish(GJBaseGameLayer*){st.mode=Mode::Record;}
'''+cut(s,'static void makeSearch(size_t index);','// arranca la busqueda')+cut(s,'static bool startRoute()', 'static Run const& bestRun')+'''
void stepBusy(GJBaseGameLayer* layer) {
 auto& s=state();
'''+cut(s,'    if (s.mode != Mode::Analyze || !s.search) return;', 'static std::string fileKey(')+'''
}
int main(int argc,char**){
 using namespace afw;
 auto& s=state();
 s.mode=Mode::Analyze;
 fastClear();
 f.checkpoints=true;
 long long ticks=0;
 int local=0;
 bool optimize=argc==1;
 bool retried=false;
 for(int i=0;i<450;++i) {
  s.macro.inputs.push_back({100.+80*i,1,true,true});
  s.macro.inputs.push_back({108.+80*i,1,true,false});
 }
 s.macro.end=36300;
 assert(prepare());
 s.phase=5;
 launch();
 int hits=0, shortened=0; int paths=0, notes=0, skips=0, holds=0;
 while(s.mode==Mode::Analyze){
  assert(s.trials<100000 && s.trialEnd>0);
  if(s.cache.hit){if(s.phase==2 && s.search->offset==0)++notes; ++hits;stepBusy(nullptr);continue;}
  if(!optimize){s.cache.eligible=false;s.referenceThrough=-1;}
  if(s.phase==2 && f.branch.replay) ++local;
  if(optimize && !retried && s.phase==2 && f.branch.replay) {
    // An inconsistent local checkpoint must force a fresh simulation.
    ++s.tick;
    activeLayer()->m_player1->m_jumpBuffered=true;
    fastTick();
    assert(s.retryRoute);
    activeLayer()->m_player1->m_jumpBuffered=false;
    stepBusy(nullptr);
    assert(!s.retryRoute && !f.branch.replay);
    retried=true;
  }
  assert(s.tick<s.trialEnd);
  while(s.tick<s.trialEnd) {
    ++s.tick;
    ++ticks;
    fastTick();
    while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
    if(s.tick%4==0) fastStep();
    if(!optimize) f.branch.cp=nullptr;
  }
  assert(!s.retryRoute);
  if(s.phase==10) {
      ++shortened;
      assert(s.queue[s.index+1].time==s.queue[s.index].time+1);
      if (s.index%4==0){s.dead=true;s.deathTick=s.tick-10;}
  }
  if(s.phase==7){++paths;assert(s.queue.size()==902);}
  else if(s.phase==1){
   ++skips;
   assert(s.queue.size()==898);
   auto tick=static_cast<int>(s.macro.inputs[s.index].time);
   s.buffer.omitted(tick+2,false);
   if ((s.index/2)%2==0) {s.dead=true;s.deathTick=tick+15;}
  } else if(s.phase==8){
   ++holds;
   int n=s.index/2;
   int time=static_cast<int>(s.macro.inputs[s.index].time);
   if(s.buffer.joining) {
      assert(n>0 && s.queue.size()==898);
      assert(s.queue[s.index-2].time==time-80 && s.queue[s.index-1].time==time+8);
      if(n%3!=0){s.dead=true; s.deathTick=time+5;}
      s.buffer.held(time+2,true);
   } else {
      assert(s.queue.size()==900 && s.queue[s.index].time==time-6);
      assert(s.queue[s.index+1].time==time+8);
      s.buffer.held(time-5,n%4!=1);
      s.buffer.held(time+2,true);
   }
  } else if(s.phase==0 || s.phase==2){
   assert(s.queue.size()==900);
   int radius=4;
   if(s.phase==2){
     assert(s.cands.size()<=7);
     if(s.search->offset==0)++notes;
     radius+=s.cands.at(s.counts.size())>0;
   }
   if(std::abs(s.search->offset)>radius){s.dead=true;s.deathTick=s.tick-1;}
  }
  stepBusy(nullptr);
 }
 assert(retried==optimize);
 assert(s.results.size()==450 && notes==449*7 && paths>0);
 assert(s.macro.inputs.size()==900);
 assert(skips==450 && holds>450);
 for(size_t i=0;i<450;i++){
   auto const& r=s.results[i];
   assert(r.checked && r.extra==(i%2==1) && r.joined==(i>0 && i%3==0));
   assert(r.buffered==(r.joined || i%4!=1));
   assert(r.holdTested && r.needsHold==(i%2==0));assert(r.window==9 && r.time==100.+80*i);
 }
 assert(((optimize && hits>1000 && local>0) || (!optimize && !hits && !local)) && shortened==450); std::cout<<"Simulated ticks "<<ticks<<" branch starts "<<local<<" reused outcomes "<<hits<<std::endl; puts("450 skip checks, hold and early press branches passed");
 printf("450 presses, %d note searches, %d extra taps, %d trials, all windows correct\\n", notes,paths,s.trials);
 s=State{};
 fastClear();
 s.mode=Mode::Analyze;
 s.macro.end=240;
 s.macro.inputs.push_back({5.,1,true,true});
 s.trialEnd=230;
 s.results.emplace_back();
 assert(checkHold() && s.phase==10);
 launch();
 assert(s.queue.size()==2 && !s.queue.back().down && s.queue.back().time==6.);
 assert(s.macro.inputs.size()==1);
 // Simultaneous P2, P1 and release must not share an editor target.
 s=State{};
 s.macro.end=500;
 s.quick=true;
 s.mode=Mode::Analyze;
 s.macro.inputs={{100.,1,false,true},{100.,1,true,true},{100.,1,true,false},{200.,1,true,true}};
 s.targets={{100.,1,true,true}};
 assert(prepare() && s.index==1 && s.measured.size()==1);
 ++s.index;
 assert(!prepare());
 s=State{};
 s.macro.end=500;
 s.macro.inputs={{20.75,1,true,false},{22.,1,true,true},{23.25,1,true,true}};
 s.div=1;
 makeSearch(1);
 assert(s.search->lo==-1 && s.search->hi==1);
 // Seven nearby presses show the same anomaly. Every affected input
 // must retain its own note and the repeats must never be cache hits.
 s=State{};
 fastClear();
 s.mode=Mode::Analyze;
 s.macro.end=900;
 for(int i=0;i<8;++i) {
   s.macro.inputs.push_back({100.+80*i,1,true,true});
   s.macro.inputs.push_back({108.+80*i,1,true,false});
 }
 assert(prepare());
 launch();
 int probes=0;
 while(s.mode==Mode::Analyze) {
   assert(s.trials<5000);
   if(s.cache.hit){assert(!s.repeatStart);stepBusy(nullptr);continue;}
   s.tick=s.trialEnd;
   if(s.phase==0 || s.phase==2) {
      int high=2;
      if(s.phase==2) {
         if(s.repeatStart) {
            if(!s.search->offset) ++probes;
            high+=s.counts.size()==s.repeatStart;
         } else high+=s.cands.at(s.counts.size())>0;
      }
      if(s.search->offset < -1 || s.search->offset>high){s.dead=true;s.deathTick=s.tick-1;}
   }
   stepBusy(nullptr);
 }
 assert(probes==14 && s.results.size()==8);
 for(int i=1;i<8;++i) assert(s.results[i].note.starts_with("Same timing"));
 puts("Seven consecutive notes, fourteen uncached repeat searches passed");


}
'''
with tempfile.TemporaryDirectory() as d:
    test=Path(d)/'session.cpp'
    exe=Path(d)/'bench'
    test.write_text(t)
    subprocess.run(['g++','-std=c++23','-O2','-D_GLIBCXX_ASSERTIONS','-Isrc',test,'-o',exe],check=True)
    subprocess.run([exe,'without-reuse'],check=True)
    subprocess.run([exe],check=True)
