"""Exercise actual replay transitions and checkpoint hooks with minimal GD stand-ins."""
from pathlib import Path
import subprocess, tempfile
session=Path('src/Session.cpp').read_text()
hooks=Path('src/Hooks.cpp').read_text()
# Static ordering checks only. FMOD playback still requires GD.
card=Path('src/Visuals.cpp').read_text().split('void showProjectionCard(',1)[1].split('\n}',1)[0]
assert card.index('parent->addChild(card') < card.index('playSong();') < card.index('introLeft =')
assert '!afw::state().framegaps) afw::playSong();' in hooks
header=Path('src/Session.hpp').read_text()
def cut(source,start,end):
    i=source.index(start)
    return source[i:source.index(end,i)]
cpp=r'''
#include <bits/stdc++.h>
#include "Framegaps.hpp"
#include "AnalysisPlan.hpp"
namespace afw {
''' + cut(header,'struct Input','struct Result') + r'''
struct CheckpointObject{};
enum class Mode{Record,Play,Analyze};
constexpr int routePhase=11;
struct State{
    Mode mode=Mode::Play;
    bool projection=false,framegaps=false,mapsOutdated=false,resetting=false,completed=false,dead=false;
    int tick=0,from=0,phase=0,restoredAt=-1;
    size_t restoredInputs=0;
    float introLeft=0;
    double accum=0,fullStep=0;
    bool checkpointIO=false,partial=false,held[2][4]{};
    CheckpointObject* loadedCheckpoint=nullptr;
    std::map<CheckpointObject*,int> checkpoints;
    struct Saved{int tick;std::vector<Input> inputs;};
    std::map<CheckpointObject*,Saved> practice;
    uint64_t gapKey=0;
    Run cur,macro;
    std::vector<Input> queue;
    std::vector<int> gapSpans;
} s;
State& state(){return s;}
bool busy(){return s.mode!=Mode::Record;}
struct Mod{
    bool enabled=true;
    static Mod* get(){static Mod m;return &m;}
    template<class T>T getSettingValue(const char*){return enabled;}
};
struct List:std::vector<CheckpointObject*>{size_t count(){return size();}};
template<class T>auto& CCArrayExt(List* p){return *p;}
struct PlayLayer{
    static PlayLayer* get(){static PlayLayer pl;return &pl;}
    bool m_isPracticeMode=true;
    List list,*m_checkpointArray=&list;
    void loadFromCheckpoint(CheckpointObject*){assert(s.checkpointIO);}
    void storeCheckpoint(CheckpointObject*){assert(s.checkpointIO);}
};
int cards=0,stops=0;
void restart(){s.dead=s.completed=false;s.tick=0;}
void clearReplayHUD(PlayLayer*){}
void showProjectionCard(PlayLayer*){++cards;s.introLeft=3;}
void stopBusy(char const*){++stops;}
''' + cut(session,'bool beginReplayGaps()', 'void togglePlayback()')+'''
void step(){
    auto& s=state();
''' + cut(session,'    if (s.mode == Mode::Play) {\n        bool finished=', '    if(s.mode==Mode::Analyze && s.phase==routePhase) return stepRoute();') + '''
}
struct Hook:PlayLayer {
''' + cut(hooks,'    void loadFromCheckpoint(', '    // analizando no se dibuja') + '''
};
}
int main(){
    using namespace afw;
    s.macro.inputs={{20,1,true,true}};
    s.macro.end=s.tick=100;
    s.gapKey=gaps::identity(s.macro);s.gapSpans={1};
    step();
    assert(cards==1 && !stops && s.framegaps && !s.tick && s.queue.size()==1);
    s.completed=true;step();assert(stops==1 && cards==1);
    s.projection=false;Mod::get()->enabled=false;step();assert(stops==2);
    Mod::get()->enabled=true;s.gapKey++;step();assert(stops==3);
    s.gapKey--;s.mapsOutdated=true;step();assert(stops==4);
    s.mapsOutdated=false;s.completed=false;s.dead=true;step();
    assert(cards==2 && !s.dead && s.framegaps);
    s.projection=false;s.completed=true;s.tick=47;step();
    assert(cards==3 && !s.completed && !s.tick);
    s.projection=false;s.gapSpans.clear();s.dead=true;step();
    assert(cards==3 && stops==5);
    s={};s.mode=Mode::Record;
    Hook h;CheckpointObject cp;
    s.cur.inputs={{101,1,true,true}};
    s.tick=101;
    for(int i=0;i<1000;i++)h.storeCheckpoint(&cp);
    s.tick=150;s.accum=1;s.held[1][1]=true;
    h.loadFromCheckpoint(&cp);
    assert(!s.accum && !s.held[1][1] && s.held[0][1] && s.cur.stitched);
    assert(s.tick==101 && s.practice.size()==1 && s.restoredInputs==1 && !s.checkpointIO);
    s.mode=Mode::Analyze;s.phase=routePhase;s.tick=17;s.resetting=true;
    h.loadFromCheckpoint(&cp);h.storeCheckpoint(&cp);
    assert(s.tick==17 && s.practice.at(&cp).tick==101 && !s.loadedCheckpoint);
    puts("Replay transitions, 1000 checkpoint saves and isolation passed");
}
'''
with tempfile.TemporaryDirectory() as folder:
    source=Path(folder)/'replay.cpp'
    source.write_text(cpp)
    exe=source.with_suffix('')
    subprocess.run(['g++','-std=c++23','-Isrc',source,'-o',exe],check=True)
    subprocess.run([exe],check=True)
