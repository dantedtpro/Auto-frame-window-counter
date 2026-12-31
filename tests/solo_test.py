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
'''+codec+cut(p,'void projClear','static float lift')+cut(p,'static std::filesystem::path projPath','std::string corridorReport()')+cut(p,'static void loadSolo','void framegapsReplay()').replace('.isObject()', '.is_object()').replace('.isArray()', '.is_array()')+'''
}
int main(){
 using namespace afw;
 GJGameLevel level;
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
 st.solo={};std::ofstream(archiveMap(id).replace_extension(".gaps"))<<"bad";
 loadSolo(&level);assert(st.solo.spans.empty() && st.gapGeneration==71 && st.gapKey==72);
}
'''
with tempfile.TemporaryDirectory() as d:
 f=Path(d)/'solo.cpp'
 f.write_text(code)
 subprocess.run(['g++','-std=c++23','-Isrc',str(f),'-o',d+'/solo'],check=True)
 subprocess.run([d+'/solo'],cwd=d,check=True)
