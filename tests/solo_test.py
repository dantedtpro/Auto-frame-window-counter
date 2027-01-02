"""Standalone map round trip using the production archive and a mock file API."""
from pathlib import Path
import tempfile, subprocess, re
s=Path("src/Session.cpp").read_text()
h=Path("src/Session.hpp").read_text()
p=Path("src/Proj.cpp").read_text()
def cut(t,a,b):return t[t.index(a):t.index(b,t.index(a))]
headers=cut(Path('tests/session_test.py').read_text(),'#include <bits','namespace afw {')
codec=cut(s,'matjson::Value runJson','void save(GJGameLevel* level, Run const& run)').replace('list.push(','list.push_back(')
codec+=re.sub(r'([a-z]+)\["(\w+)"\]\.as\w+\(\)\.unwrapOr\(([^)]+)\)',r'\1.value("\2",\3)',cut(s,'Run parseRun(matjson::Value root)','std::string overlayText()'))
codec=codec.replace('value("t",0)','value("t",0.)')
code=headers+'''
#include "History.hpp"
#include <nlohmann/json.hpp>
namespace afw {
'''+cut(h,'struct Input','// Geode 6')+cut(h,'enum class Mode','State& state();')+'''
State st;
State& state(){return st;}
namespace fmt {using std::format;}
namespace matjson {using Value=nlohmann::json;constexpr int NO_INDENTATION=-1;}
struct GJGameLevel {std::optional<int> m_levelID=42; std::string m_levelString="abc",m_levelName="test";bool m_twoPlayerMode=true;};
std::filesystem::path saveDir(){return ".";}
std::string utf(std::filesystem::path p){return p.string();}
using ByteVector=std::vector<unsigned char>;
enum class NotificationIcon{Error};
struct Notification { static Notification* create(const char*,NotificationIcon){std::abort();} void show(){} };
namespace utils::file {
template<class T>struct Result { T data; operator bool()const{return !data.empty();} T unwrap(){return data;} };
struct Written {bool ok;bool isOk(){return ok;}};
Written writeBinary(std::string path,ByteVector const& b){
 std::ofstream f(path,std::ios::binary);f.write((const char*)b.data(),b.size());return {bool(f)};}
Result<ByteVector> readBinary(std::string path){auto b=history::read(path);return {ByteVector(b.begin(),b.end())};}
Result<matjson::Value> readJson(std::string path){return {matjson::Value::parse(history::read(path))};}
}
using cocos2d::CCPoint;
struct PlayerObject {
 bool m_isShip=false,m_isUpsideDown=false,m_wasTeleported=false;
 float m_vehicleSize=1,dy=0;
 CCPoint getPosition(){return {100,20};}
 struct Rect {CCPoint origin;struct Size{float width,height;}size;};
 Rect getObjectRect(){return {{85,5+dy},{30,30}};}
};
struct GapLayer {
 PlayerObject* m_player1;
 PlayerObject* m_player2;
 struct Game {bool m_isDualMode=false;} m_gameState;
};
bool fastChecking(){return false;}
'''+codec+cut(p,'void projClear','static std::filesystem::path projPath').replace('GJBaseGameLayer*','GapLayer*')+cut(p,'static std::filesystem::path projPath','std::string corridorReport()')+cut(p,'static void loadSolo','void framegapsReplay()').replace('.isObject()', '.is_object()').replace('.isArray()', '.is_array()')+'''
std::filesystem::path macroPath(GJGameLevel*){return "./macro-42.json";}
'''+cut(s,'static bool matchesSelection','void loadResults')+cut(s,'bool selectVerifiedRoute','Run load(GJGameLevel* level)')+'''
}
int main(){
 {
    afw::State s;
    s.last.end=55;s.macro.end=12;s.analyzed.end=40;s.cutRun=true;
    s.gapKey=77;s.gapGeneration=99;s.mapsOutdated=true;s.lstar=4;
    s.archive.emplace(afw::State::Archive{});s.exchangeArchive();
    assert(!s.last.end && !s.gapKey && !s.mapsOutdated);
    s.last.end=110;s.gapKey=777;s.lstar=20;
    s.restoreArchive();s.restoreArchive();
    assert(s.last.end==55 && s.macro.end==12 && s.analyzed.end==40 && s.cutRun &&
           s.gapKey==77 && s.gapGeneration==99 && s.mapsOutdated && s.lstar==4);
 }
 using namespace afw;
 GJGameLevel level;
 PlayerObject a,b;GapLayer layer{&a,&b};
 st.mode=Mode::Analyze;st.phase=5;
 for(st.tick=1;st.tick<=5;++st.tick)projTick(&layer);
 projEnd(true);
 st.phase=0;
 for(st.tick=1;st.tick<=5;++st.tick){a.dy=st.tick==3?14.f:0.f;projTick(&layer);}
 assert(st.gapTrial.size()==3 && st.gapTrial[0].tick==2 &&
        st.gapTrial[1].box.y==19 && st.gapTrial[2].tick==4);
 projEnd(true);
 st=State{};

 Run solved;
 solved.completed=solved.imported=true;solved.end=400;
 solved.inputs.push_back({12.,1,true,true});
 auto text=runJson(solved).dump();
 std::ofstream(macroPath(&level))<<"original";
 assert(selectVerifiedRoute(&level,solved,text));
 assert(history::read(macroPath(&level))==text && st.last.end==400);
 int backups=0;
 for(auto const& e:std::filesystem::directory_iterator("."))
    if(e.path().extension()==".bak"){assert(history::read(e.path())=="original");++backups;}
 assert(backups==1);
 assert(selectVerifiedRoute(&level,solved,text));
 auto later=solved;later.inputs.push_back({20.,1,true,false});
 assert(!matchesSelection(later,solved,false) && matchesSelection(later,solved,true));
 later.inputs.front().p1=false;
 assert(!matchesSelection(later,solved,true));
 assert(!history::replaceSlot(macroPath(&level),"") && history::read(macroPath(&level))==text);
 assert(history::replaceSlot(macroPath(&level),"next") && history::read(macroPath(&level))=="next");
 st=State{};

 st.mapOnly=true;st.macro.end=20;
 st.macro.inputs.push_back({4.5,1,true,true});
 st.last=st.macro;st.buildingSource=gaps::identity(st.last);
 st.refPos.push_back({20,50});
 for(auto& map:st.gapMap.players)map.add({20,20,10,10},true);
 projBuild(&level);auto id=st.gapGeneration;assert(id);
 projClear();st.mapOnly=false;st.gapGeneration=71;st.gapKey=72;
 level.m_levelString="edited";loadSolo(&level);assert(st.solo.spans.empty());
 level.m_levelString="abc";loadSolo(&level);
 assert(st.solo.generation==id && !st.solo.spans.empty() && st.soloRun.inputs.front().time==4.5);
 assert(st.gapGeneration==71 && st.gapKey==72);
 auto fake=id+1;
 std::filesystem::copy_file(archiveMap(id),archiveMap(fake));
 std::filesystem::copy_file(archiveMap(id).replace_extension(".gaps"),archiveMap(fake).replace_extension(".gaps"));
 projLoad(&level,fake);assert(!st.gapGeneration && st.gapSpans.empty());
 st.gapGeneration=71;st.gapKey=72;
 st.solo={};std::ofstream(archiveMap(id).replace_extension(".gaps"))<<"bad";
 loadSolo(&level);assert(st.solo.spans.empty() && st.gapGeneration==71 && st.gapKey==72);
}
'''
with tempfile.TemporaryDirectory() as d:
 f=Path(d)/'solo.cpp'
 f.write_text(code)
 subprocess.run(['g++','-std=c++23','-Isrc',str(f),'-o',d+'/solo'],check=True)
 subprocess.run([d+'/solo'],cwd=d,check=True)
