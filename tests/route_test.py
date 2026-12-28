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
struct State {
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
struct Player {bool m_isShip=false,m_isDart=false,m_isSwing=false;float getPositionY(){return 3;}};
int loaded=0, resets=0;
struct PlayLayer {
 struct Level {struct Id {int value(){return 1;}} m_levelID;} l,*m_level=&l;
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
void restart(){s.tick=0;s.next=0;s.dead=s.completed=false;++resets;}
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
 assert(full==2 && loaded>0 && written==1 && result.starts_with("Verified"));
 assert(std::filesystem::exists("importar/test.afw.json"));
 result.clear();
 startRouteSearch(pl);job.start-=std::chrono::minutes(15);s.tick=4;stepRoute();
 assert(result.empty() && written==1);
 pl->m_gameState.m_isDualMode=true; pl->b.m_isDart=true;
 s.tick=s.deathTick=100;s.dead=true;stepRoute();
 assert(!job.planner.beam.empty() && job.planner.beam.front().airborne);
 pl->m_gameState.m_isDualMode=false;pl->b.m_isDart=false;
 result.clear();s.last.inputs={{100,1,true,true},{140,1,true,false}};
 startRouteSearch(pl);
 for(int i=0;i<3;i++){s.tick=i==2?504:500;s.next=2;s.completed=true;stepRoute();}
 assert(result.starts_with("Inconsistent") && written==1);
 puts("Verified export, checkpoint, no timeout and inconsistent finish passed");
}
'''
with tempfile.TemporaryDirectory() as d:
    path=Path(d)/"test.cpp"
    path.write_text(cpp)
    subprocess.run(["g++","-std=c++23","-D_GLIBCXX_ASSERTIONS","-Isrc",path,"-o",Path(d)/"test"],check=True)
    subprocess.run(["./test"],cwd=d,check=True)
