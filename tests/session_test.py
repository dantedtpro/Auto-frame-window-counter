"""Run from repository root with Python 3 and g++ 13+. Artificial outcomes, no GD physics."""
from pathlib import Path
import tempfile, subprocess
fast=Path("src/Fast.cpp").read_text().split("namespace afw {",1)[1]
h=Path('src/Session.hpp').read_text()
s=Path('src/Session.cpp').read_text()
def cut(t,a,b):return t[t.index(a):t.index(b,t.index(a))]
t='''#include <bits/stdc++.h>
#include <format>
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
bool fastSetting=false, deepSetting=false;
struct Mod {
 static Mod* get(){static Mod m;return &m;}
 template<class T> T getSettingValue(std::string key){
 if constexpr(std::is_same_v<T,std::string>) return key=="precision"?(deepSetting?"Deep":fastSetting?"Fast":"Max"):"Off";
 else return key=="find-extra" || key=="weird-patterns" || key=="until-next" ? 1 : key=="margin-frames"?15:key=="survive-frames"?120:key=="cbf-up-to"?2:0;
 }
};
int measureLimit(){return 12;}
using cocos2d::CCPoint;
template<class T> using Ref=T*;
struct PlayerObject {
    double m_yVelocity=0,m_gravity=1,m_playerSpeed=1;
    bool m_isUpsideDown=false,m_isShip=false,m_isDart=false,m_isRobot=false,m_isSwing=false,
         m_isBird=false,m_isBall=false,m_isSpider=false,m_isOnGround=false,m_jumpBuffered=false;
    bool m_isDashing=false,m_wasTeleported=false,m_isOnSlope=false,m_wasOnSlope=false;
    float m_vehicleSize=1;
    CCPoint getPosition(){return {float(st.tick),1};}
};
namespace tc {struct PlayerState{
    static PlayerState of(PlayerObject*){return {};}
    bool sameMode(PlayerObject*){return true;}
    void applyTo(PlayerObject*){}
};}
struct PlayLayer {
    float getCurrentPercent(){return 80.f;}
    struct Objects {void addObject(CheckpointObject*){} void removeObject(CheckpointObject*){} int count(){return 0;}} objs,*m_checkpointArray=&objs;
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
void learningReset(){} void learningCommit(bool){}
bool inEditor(){return false;}
bool needReference(){return true;}
void projEnd(bool){}
void checkStep(bool){}
void repairStep(bool){}
void stopBusy(const char*){abort();}
void notify(std::string const&){}
namespace fmt {template<class... T> std::string format(std::string msg,T... args){return std::vformat(msg,std::make_format_args(args...));}}
void finish(GJBaseGameLayer*){st.mode=Mode::Record;}
'''+cut(s,'static void makeSearch(size_t index);','// arranca la busqueda')+cut(s,"static bool truncateAt(int tick)", "static void startRepair()")+cut(s,"static void observeReference(bool died)", "// Despues de cada update")+cut(s,'static bool startRoute()', 'static Run const& bestRun')+'''
void stepBusy(GJBaseGameLayer* layer) {
 auto& s=state();
'''+cut(s,'    if (s.mode != Mode::Analyze || (!s.search && !s.mapOnly)) return;', 'static std::string fileKey(')+'''
float progress();
constexpr int routePhase=11;
std::string routeStatus(){return "Route";}
float routeProgress(){return 0;}
'''+cut(s,'std::string overlayText()', '} // namespace afw')+'''
}
int main(int argc,char**){
 using namespace afw;
 auto& s=state();
 s.mode=Mode::Analyze;s.full=true;s.phase=5;
 s.macro.inputs={{100.,1,true,true},{110.,1,true,false},{600.,1,true,true}};
 s.macro.completed=true;s.macro.end=s.end=1000;
 s.tick=s.deathTick=400;s.dead=true;s.deathPercent=80;
 observeReference(true);
 assert(truncateAt(400)&&s.macro.inputs.size()==2 && s.cutPercent==80 && s.reportedDeath && s.cutRun && !s.macro.completed);
 assert(s.analysisNotice.find("analyzing only to")!=std::string::npos);
 s=State{};s.phase=5;s.full=true;s.trialEnd=900;
 observeReference(false);assert(!s.macro.completed && s.macro.end==900);
 s.completed=true;s.finishTick=870;
 observeReference(false);assert(s.macro.completed && s.macro.end==870);
 s=State{};s.mode=Mode::Analyze;
 fastClear();
 long long ticks=0;
 int local=0;
 bool optimize=argc!=2;
 s.libraryRun=argc==3;
 fastSetting=s.libraryRun;
 if(s.libraryRun) s.profile="Max";
 if(argc==4)s.profile="Deep";
 bool retried=false,verifiedLocal=false;
 for(int i=0;i<450;++i) {
  if(s.libraryRun) s.prior.push_back({100.+80*i,1,true,true,9,""});
  s.macro.inputs.push_back({100.+80*i,1,true,true});
  s.macro.inputs.push_back({108.+80*i,1,true,false});
 }
 s.macro.end=36300;
 fastClear(); assert(f.jumpOnly); f.checkpoints=true;
 assert(prepare());
 assert(s.search->mode==(argc==4?Precision::Deep:Precision::Max));
 s.phase=s.libraryRun?6:5;
 s.alignReference=s.libraryRun;
 launch();
 int hits=0, shortened=0; int paths=0, notes=0, skips=0, holds=0;
 while(s.mode==Mode::Analyze){
  assert(s.trials<100000 && s.trialEnd>0);
  if(s.cache.hit){if(s.phase==2 && s.search->offset==0)++notes; ++hits;stepBusy(nullptr);continue;}
  if(!optimize){s.cache.eligible=false;s.referenceThrough=-1;}
  if(optimize && !verifiedLocal && f.nearWindow.replay) {
    ++s.tick;
    activeLayer()->m_player1->m_gravity=2;
    fastTick();assert(s.retryRoute);
    activeLayer()->m_player1->m_gravity=1;
    verifiedLocal=true;stepBusy(nullptr);
    assert(!s.retryRoute && !f.nearWindow.replay);
    continue;
  }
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
  while(s.tick<s.trialEnd && !(s.phase==0 && s.converged)) {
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
  if(s.phase==7){++paths;auto p=s.probes.at(s.probeAt);assert(s.queue.size()==(p.again?904:902));assert(s.settle==(p.again?p.again+4:p.release));}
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
 assert(retried==optimize && verifiedLocal==optimize);
 assert(s.results.size()==450 && notes==449*7 && paths>0);
 assert(s.eta.map.samples==size_t(paths) && s.eta.press.samples==450 && !s.eta.release.samples);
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
 if(argc==4)return 0;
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
 if(fastSetting) {
    s.macro.inputs={{40.,1,true,true}};
    makeSearch(0);
    assert(s.search->mode==Precision::Fast);
    fastSetting=false;
 }
 // 100 seconds of released input. Count only the repeated pre-tap
 // work removed by rolling snapshots and inject a bad restore.
 s=State{};
 fastClear();
 f.checkpoints=true;
 s.mode=Mode::Analyze;
 s.phase=5;
 s.macro.end=24100;
 s.macro.inputs={{24000.,1,true,true},{24008.,1,true,false}};
 assert(prepare()); s.phase=5;
 s.referenceThrough=24100;
 for(s.tick=1;s.tick<=24100;++s.tick) fastTick();
 s.phase=7;
 s.probes=plan::probes(s.macro.inputs,24100);
 long long before=0,after=0;
 bool recovered=false;
 for(s.probeAt=0;s.probeAt<s.probes.size();++s.probeAt) {
    auto tap=s.probes[s.probeAt].press;
    launch();
    if(!recovered && f.probeReplay) {
        ++s.tick;
        activeLayer()->m_player1->m_jumpBuffered=true;
        fastTick();
        activeLayer()->m_player1->m_jumpBuffered=false;
        assert(s.retryRoute);
        stepBusy(nullptr);
        assert(!s.tick && !s.retryRoute && !f.probeReplay);
        recovered=true;
    }
    before+=tap;
    after+=tap-s.tick;
    while(s.tick<tap) {
        ++s.tick;
        fastTick();
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick) ++s.next;
        if(s.tick%4==0)fastStep();
    }
    assert(!s.retryRoute);
 }
 assert(recovered && after<before/5);
 std::cout<<"Pre-tap ticks "<<before<<" -> "<<after<<std::endl;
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
 s=State{};s.started=std::chrono::steady_clock::now();s.mode=Mode::Analyze;
 s.phase=5;s.full=true;
 assert(overlayText().find("ETA calibrating")!=std::string::npos);
 s.phase=0;s.macro.end=600;s.macro.inputs={{30.,1,true,true},{70.,1,true,false}};
 assert(prepare());s.measured={0,1};s.pressPrefix={0,1,1};
 for(int i=0;i<8;++i)s.eta.press.add(2.);
 assert(overlayText().find("ETA 0m 04s")!=std::string::npos);
 // Dedicated map pass, separate P1/P2 and no window search.
 s=State{};s.mapOnly=s.probeBoth=s.full=true;s.mode=Mode::Analyze;
 s.macro.inputs={{40.,1,true,true},{60.,1,false,true},{90.,1,true,false},{130.,1,false,false},{170.,1,true,true},{210.,1,true,false}};
 s.macro.end=320;s.phase=5;s.index=s.macro.inputs.size();
 s.results.push_back({9.,1,true,true,7,""});
 fastClear();launch();
 s.tick=320;stepBusy(nullptr);
 int removed=0,passes=0;
 while(s.mode==Mode::Analyze) {
    assert(!s.search && s.phase==7 && ++passes<200);
    assert(overlayText().find("ETA ")!=std::string::npos && progress()<1);
    auto probe=s.probes.at(s.probeAt);
    if(probe.omit){++removed;assert(s.queue.size()==4);}
    assert(std::is_sorted(s.queue.begin(),s.queue.end(),[](auto& a,auto& b){return a.time<b.time;}));
    s.tick=s.trialEnd;stepBusy(nullptr);
 }
 assert(removed==4 && passes>4 && s.results.size()==1 && s.results[0].window==7);
 assert(!s.eta.edgeTrials && s.eta.map.samples==s.probes.size());
 s.gapKey=41;s.gapGeneration=42;s.mapsOutdated=true;
 s.swapMap(s.parked);assert(!s.gapKey && !s.gapGeneration && !s.mapsOutdated);
 s.swapMap(s.parked);assert(s.gapKey==41 && s.mapsOutdated);
 // Interleaved quarter-tick holds. Moving P1 must never retime P2,
 // cross a neighbouring press, or merge two taps on the same channel.
 for(std::string profile:{"Fast","Normal","Max","Deep"}) {
    s=State{};s.mode=Mode::Analyze;s.profile=profile;s.macro.end=250;
    for(int i=0;i<40;++i) {
        double t=100.+i*.5;
        s.macro.inputs.push_back({t,1,i%2==0,true});
        s.macro.inputs.push_back({t+.25,1,i%2==0,false});
    }
    fastClear();s.div=16;s.index=40;makeSearch(s.index);
    assert(s.search->lo==-11 && s.search->hi==15);
    for(int offset=-11;offset<=15;++offset) {
        s.search->offset=offset;launch();
        // Last subdivision leaves no legal release before the next P1 press.
        if(offset==15){assert(s.invalidTiming && s.cache.hit);continue;}
        assert(!s.invalidTiming && s.queue.size()==80);
        double last[2]={}; int p2=2;
        for(auto const& e:s.queue) {
            assert(e.time>last[e.p1]);last[e.p1]=e.time;
            if(!e.p1) {
                assert(e.time==s.macro.inputs[p2].time && e.down==s.macro.inputs[p2].down);
                p2+=e.down?1:3;
            }
        }
    }
    s.phase=1;launch();
    assert(s.queue.size()==78 && s.queue[40].time==110.5 && !s.queue[40].p1);
 }
 puts("Interleaved P1/P2 fractional spam passed on all four profiles");
 // Deep uses the next press on this channel even when P2 presses
 // at the original tick. Test custom margins and short fixed horizons.
 s=State{};
 deepSetting=true;
 s.macro.end=1000;
 s.macro.inputs={{100.,1,true,true},{100.,1,false,true},{110.,1,true,false},{125.,1,true,true}};
 s.macro.inputs[0].fly=true;
 assert(prepare() && s.search->mode==Precision::Deep);
 s.timingSettings=s.untilNext=true;
 s.marginFrames=4;
 assert(deadline()==129);
 s.marginFrames=7;
 assert(deadline()==132);
 s.untilNext=false;s.surviveFrames=1;s.search->offset=8;
 assert(deadline()==109);
 s.untilNext=true;
 s.macro.inputs={{100.,1,true,true},{109.,1,true,false},{113.,1,true,true},{120.,1,true,false}};
 s.macro.inputs[1].hold=true;
 makeSearch(0);
 s.search->offset=10;
 launch();
 assert(s.invalidTiming && s.cache.hit);
 s.phase=2;s.follow=2;s.cands={-4};s.counts.clear();
 s.macro.inputs[1].hold=false;
 makeSearch(2);
 assert(s.search->lo==-7 && s.search->allowOffCenter);
 s.phase=0;
 s.profile="Max";
 makeSearch(0);
 assert(s.search->mode==Precision::Max);
 // Every ordered source/destination pair uses the selected model.
 for(std::string origin:{"Fast","Normal","Max","Deep"}) {
    for(std::string dest:{"Fast","Normal","Max","Deep"}) {
        s=State{};s.mode=Mode::Analyze;s.libraryRun=true;s.profile=dest;
        s.prior={{100.,1,true,true,4,origin}};
        s.macro.end=300;
        s.macro.inputs={{100.,1,true,true},{100.,1,false,true},{109.,1,true,false},{125.,1,true,true}};
        s.macro.inputs[2].hold=true;
        s.timingSettings=s.untilNext=true;s.marginFrames=4;
        assert(prepare());
        auto mode=dest=="Fast"?Precision::Fast:dest=="Normal"?Precision::Normal:dest=="Max"?Precision::Max:Precision::Deep;
        assert(s.search->mode==mode && deadline()==129);
        s.macro.inputs[3].time=113;
        s.search->offset=10;launch();assert(s.invalidTiming);
        s.macro.inputs[3].time=125;
        s.index=2;makeSearch(2);assert(s.search->lo==-8 && s.search->hi==12);
        s.untilNext=false;s.surviveFrames=1;s.search->offset=10;assert(deadline()==120);
    }
 }
 // Only prune genuine deaths before every legal follow-up.
 for(int death:{180,207,208,209}) {
    s=State{};s.mode=Mode::Analyze;s.profile="Deep";s.phase=2;
    s.macro.end=500;
    s.macro.inputs={{100.,1,true,true},{120.,1,true,false},{220.,1,true,true},{250.,1,true,false}};
    s.follow=2;s.cands={-3,0};s.sampled=true;
    fastClear();makeSearch(2);launch();
    assert(s.search->lo==-12 && s.search->allowOffCenter);
    s.tick=s.deathTick=death;s.dead=true;
    stepBusy(nullptr);
    assert((!s.counts.empty())==(death==180));
 }
 // A held input straddles the normal checkpoint position. Restore
 // only from a released state and compare the full trace until divergence.
 s=State{};s.mode=Mode::Analyze;s.profile="Deep";s.phase=2;
 s.macro.end=500;s.macro.inputs={{110.,1,true,true},{198.,1,true,false},{200.,1,true,true},{222.,1,true,false}};
 s.macro.inputs[1].hold=true;
 s.follow=2;s.cands={-2};s.sampled=true;
 fastClear();f.checkpoints=true;f.ref.resize(501);makeSearch(2);
 int resumed=0;
 for(int offset=0;offset<=12;++offset) {
    s.search->offset=offset;launch();
    resumed+=s.tick;
    while(s.tick<208) {
        ++s.tick;fastTick();
        while(s.next<s.queue.size() && s.queue[s.next].time<=s.tick)++s.next;
        if(s.tick%4==0) fastStep();
    }
    assert(!s.retryRoute);
 }
 std::cout<<"Overlapping hold, prefix ticks avoided "<<resumed<<std::endl;
 assert(resumed==1200);
 // A death before a late shifted press eliminates only identical prefixes.
 for(auto profile:{"Fast","Normal","Max","Deep"}) {
    s=State{};s.mode=Mode::Analyze;s.profile=profile;s.phase=0;
    s.macro.end=500;s.macro.inputs={{100.,1,true,true},{130.,1,true,false}};
    fastClear();assert(prepare());s.div=4;makeSearch(0);
    int runs=0;
    while(!s.search->done) {
        launch();double at=s.queue[0].time;
        if(!s.cache.hit) {
           ++runs;
           s.dead=at<98. || at>=103.;s.deathTick=s.dead?(at<98.?110:102):-1;
           s.tick=s.dead?104:s.trialEnd;
           s.cache.remember({s.deathTick,s.tick,false});
        }
        assert(s.dead==(at<98. || at>=103.));
        s.search->report(!s.dead);
    }
    std::cout<<profile<<" late edge, physical trials "<<runs<<" valid "<<s.search->count()<<std::endl;
    if(s.profile=="Deep")assert(runs<70 && s.search->count()==20);
 }
 // A dense centre with a full reference and no possible new anchor
 // should not reset the level. Unconfirmed references must still run.
 for(int through:{-1,500}) {
    s=State{};s.mode=Mode::Analyze;s.profile="Max";
    s.macro.end=500;s.macro.inputs={{33.,1,true,true},{50.,1,true,false}};
    s.referenceThrough=through;
    fastClear();f.checkpoints=true;assert(prepare());launch();
    assert(s.cache.hit==(through==500));
 }
 // End-to-end Deep pass. A distant island must survive both coarse
 // and fractional searches despite four consecutive failures.
 s=State{};
 fastClear();
 s.mode=Mode::Analyze;
 s.macro.end=700;
 s.macro.inputs={{100.,1,true,true},{140.,1,true,false},{220.,1,true,true},{260.,1,true,false}};
 s.baseDiv=4;
 assert(prepare());
 s.phase=5;
 launch();
 int deepTrials=0;
 while(s.mode==Mode::Analyze) {
    assert(++deepTrials<5000);
    if(!s.cache.hit) {
        s.tick=s.trialEnd;
        if(s.phase==0 || s.phase==2) {
            int off=s.search->offset;
            if(off && (off<5*s.div || 2*off>11*s.div)) {
                s.dead=true;
                s.deathTick=s.tick-1;
            }
        }
    }
    stepBusy(nullptr);
 }
 assert(s.results.size()==2);
 for(auto const& r:s.results)assert(r.fine && r.window==1. && r.tag=="*");
 puts("Deep fractional split-window replay passed");
 deepSetting=false;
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
 for(int kind=0;kind<4;++kind) {
    s=State{};fastClear();s.mode=Mode::Analyze;
    s.macro.inputs={{20.,1,true,true},{20.5,1,true,false}};
    s.macro.end=60;
    s.macro.completed=true;
    assert(prepare());s.phase=1;
    s.results.push_back({20.,1,true,true,1.,""});
    launch();s.tick=s.trialEnd;
    for(int tick=21;tick<=s.tick;++tick) {
        if(kind==3 && tick==25)continue;
        s.buffer.omitted(tick,kind!=1 || tick!=22);
    }
    if(kind==2){s.dead=true;s.deathTick=30;}
    stepBusy(nullptr);
    assert(s.results[0].valid()==(kind!=0));
    if(!kind)assert(s.results[0].window==0 && s.results[0].tag=="skip" && s.macro.inputs.size()==2);
 }
 puts("Inert, route-changing, required and incomplete micro-click checks passed");


}
'''
with tempfile.TemporaryDirectory() as d:
    test=Path(d)/'session.cpp'
    exe=Path(d)/'bench'
    test.write_text(t)
    subprocess.run(['g++','-std=c++23','-O2','-D_GLIBCXX_ASSERTIONS','-Isrc',test,'-o',exe],check=True)
    subprocess.run([exe,'without-reuse'],check=True)
    subprocess.run([exe],check=True)
    subprocess.run([exe,"library","max"],check=True)
    subprocess.run([exe,"test","deep","450"],check=True)
