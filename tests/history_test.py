"""Exercise the real archive scan on temporary directories without Geode."""
from pathlib import Path
import tempfile, subprocess
src=Path('src/Library.cpp').read_text()
code=src[src.index('std::vector<fs::path> listAnalyses()'):src.index('// carga macro')]
code=code.replace('.isObject()', '.is_object()').replace('.isArray()', '.is_array()').replace('root["gapGeneration"].asString().unwrapOr("")','root.value("gapGeneration",std::string{})')
test=r'''
#include "History.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
namespace afw {
namespace fs=std::filesystem;
fs::path saveDir(){return "save";}
fs::path configDir(){return "config";}
std::string utf(fs::path p){return p.string();}
namespace utils::file {
struct Result {
 nlohmann::json data;
 operator bool(){return !data.is_discarded();}
 auto unwrap(){return data;}
};
Result readJson(std::string file){return {nlohmann::json::parse(history::read(file),nullptr,false)};}
}
namespace fmt {
std::string format(const char*,std::string s,std::string key){return "Recovered "+s+" - "+key+".json";}
}
enum class NotificationIcon{Error};
struct Notification{
 static Notification* create(const char*, NotificationIcon){static Notification n;return &n;}
 void show(){}
};
'''+code+r'''
}
int main(){
 using namespace afw;
 std::string doc=R"({"results":[1],"macro":{"inputs":[1]},"gapGeneration":"88"})";
 auto primary=saveDir()/"analyses/a.json";
 auto backup=configDir()/"analysis-backups/a.json";
 assert(history::publish(backup,doc));
 assert(!history::publish(backup,"bad"));
 assert(listAnalyses().size()==1 && history::read(primary)==doc);
 fs::remove(backup);
 assert(listAnalyses().size()==1 && history::read(backup)==doc);
 std::ofstream(primary)<<"{";
 assert(listAnalyses().at(0)==backup && history::read(primary)=="{");
 assert(history::publish(configDir()/"analyses/older.JSON",doc));
 assert(history::publish(saveDir()/"analisis-match.json",doc));
 assert(history::publish(saveDir()/"analisis-other.json",R"({"results":[1],"sourceRun":{"inputs":[1]},"gapGeneration":"87"})"));
 assert(listAnalyses().size()==3 && listAnalyses().size()==3);
 assert(history::read(saveDir()/"analyses/older.JSON")==doc);
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'history.cpp'
    p.write_text(test)
    subprocess.run(['g++','-std=c++23','-Isrc',str(p),'-o',str(p.with_suffix(''))],check=True)
    subprocess.run([str(p.with_suffix(''))],cwd=d,check=True)
