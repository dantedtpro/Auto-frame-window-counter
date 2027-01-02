"""Exercise personal measurements and English report logic with fake UI callbacks."""
from pathlib import Path
import tempfile,subprocess
h=Path('src/Session.hpp').read_text()
s=Path("src/Session.cpp").read_text()
ui=Path("src/Menu.cpp").read_text()
def cut(t,a,b):return t[t.index(a):t.index(b,t.index(a))]
cpp=r'''
#include <bits/stdc++.h>
#include "Forecast.hpp"
namespace fmt {using std::format;}
namespace afw {
'''+cut(h,'struct Input','// Geode 6')+r'''
struct PlayLayer {
 bool m_isPracticeMode=false,m_startPosObject=false;
 struct P{bool m_isDart=false,m_isShip=false,m_isSwing=false;} p,*m_player1=&p;
 static PlayLayer* get(){static PlayLayer pl;return &pl;}
};
struct State {
 uint64_t skillEpoch=1;
 int tick=150,from=0,end=150,restoredInputs=0;
 bool temporary=false,partial=false,mapsOutdated=false,cutRun=false;
 Run analyzed,cur;
 std::string feedback;
 std::chrono::steady_clock::time_point feedbackAt;
 std::vector<Result> results;
};
State& state(){static State s;return s;}
bool busy(){return false;}bool inEditor(){return false;}
int logs=0;
skill::Outcomes outcomes;
uint64_t profileGeneration(){return logs;}
skill::Outcomes recentAttempts(){return outcomes;}
void logAttempt(skill::Impact hit){outcomes.add(hit);++logs;}
PlayLayer* activeLayer(){return PlayLayer::get();}
std::string corridorReport(){return "";}
struct Mod {static Mod* get(){static Mod m;return &m;}template<class T>T getSettingValue(const char*){return true;}};
'''+cut(s,'void deathReport(bool died,','static int modeOf')+r'''
struct Popup{
 virtual void onExit(){}
 virtual void update(float){}
 void scheduleUpdate(){}void unscheduleUpdate(){}
};
enum class NotificationIcon{Error};
struct Notification {static Notification* create(const char*,NotificationIcon){abort();} void show(){}};
bool learningProfileReady(){return true;}
std::string learningStatus(){return "ok";}
int s_tab=5;
struct Pt{float x,y;};
struct Menu:Popup {
 void changed(){abort();} // Bands callback also present in the real popup.
 float CX=280;
 bool m_byDifficulty=false,m_closed=false,m_scanning=false;
 float m_scanDelay=3;int scans=0;
 void refreshMacros(bool background){assert(background);++scans;m_scanning=true;}
 int m_menu=0;
 void label(std::string text,Pt,float,std::array<int,3> c={},float w=0,float a=0){labels.push_back(text);}
 std::vector<std::string> labels;
 void button(int,std::string,Pt,float,std::function<void()>,std::string s=""){}
 void later(){}
'''+cut(ui,'    struct Task {','    // dificultad por modo')+r'''
};
}
int main(){
 using namespace afw;
 auto& s=state();
 s.analyzed.completed=true;s.analyzed.end=150;
 s.analyzed.inputs={{100,1,true,true},{115,1,true,false}};
 s.cur=s.analyzed;
 s.results={{100,1,true,true,3,""}};
 auto& r=s.results[0];r.early=1;r.late=1;r.personal.main.ok={-1,0,1};
 PlayLayer::get()->m_isPracticeMode=true;
 deathReport(true,{});assert(!r.habit.n && s.feedback.contains("in window"));
 s.cur.inputs[0].time=103;deathReport(true,{});assert(s.feedback.contains("2.00 ticks late"));
 s.cur.inputs[0].time=97;deathReport(true,{});assert(s.feedback.contains("2.00 ticks early"));
 r.personal.main.ok={-1,0,1,5,6};s.cur.inputs[0].time=104;deathReport(true,{});
 assert(s.feedback.contains("1.00 ticks early"));
 s.cur.inputs.clear();deathReport(true,{});assert(s.feedback.contains("missed press, closed 44.00"));
 s.tick=0;deathReport(true,{});assert(s.feedback.contains("tick unavailable"));
 s.tick=450;deathReport(true,{});assert(s.feedback.contains("no recent"));
 s.tick=150;s.cur=s.analyzed;r.personal.main.ok={-1,0,1};
 PlayLayer::get()->m_isPracticeMode=false;
 s.cur.stitched=true;deathReport(true,{});assert(!r.habit.n);
 s.cur.stitched=false;
 s.partial=true;deathReport(true,{});s.partial=false;
 s.restoredInputs=1;deathReport(true,{});s.restoredInputs=0;
 s.from=20;deathReport(true,{});s.from=0;
 assert(!r.habit.n && !logs);
 for(int i=0;i<12;++i) {
    s.cur.inputs.front().time=i%2?102:100;
    deathReport(true,{});
 }
 assert(r.habit.n==12 && r.habit.mean()==1 && logs==12);
 Menu ui;ui.train();
 for(int i=0;i<2000 && !ui.m_model;++i) {
    ui.update(.016f);std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }
 assert(ui.m_model && ui.m_model->all.enough());
 assert(!ui.m_model->all.hits && ui.m_model->clicks[0].hits>0);
 for(int i=0;i<5;++i){ui.m_view=i;ui.train();}
 assert(std::any_of(ui.labels.begin(),ui.labels.end(),[](auto& x){return x.starts_with("Level estimate   ");}));
 assert(ui.m_forecast.attempts==12 && ui.m_forecast.spots.size()==1);
 ++s.skillEpoch;ui.update(.01f);assert(!ui.m_model);
 s.analyzed.inputs.back().hold=true;
 ui.train();
 for(int i=0;i<2000 && !ui.m_model;++i) {
    ui.update(.016f);std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }
 assert(ui.m_model && !ui.m_model->complete && !ui.m_model->all.enough());
 s_tab=1;ui.update(2.f);assert(!ui.scans);
 ui.update(1.f);ui.update(5.f);assert(ui.scans==1);
 ui.onExit();assert(ui.m_closed);
}
'''
with tempfile.TemporaryDirectory() as d:
 f=Path(d)/"human.cpp"
 f.write_text(cpp)
 subprocess.run(["g++","-std=c++23","-pthread","-Isrc",str(f),"-o",d+"/test"],check=True)
 subprocess.run([d+"/test"],cwd=d,check=True)
