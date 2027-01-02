"""Run the real Home, Analysis and Options builders with bounded mock buttons.
Checks layout in GD points, not game font metrics or native input dispatch."""
from pathlib import Path
import subprocess,tempfile
s=Path("src/Menu.cpp").read_text()
def part(a,b):
    return s[s.index(a):s.index(b,s.index(a))]
cpp=r'''
#include <bits/stdc++.h>
namespace fmt {using std::format;}
struct Point {float x,y;};
struct ccColor3B {int r,g,b;};
struct Mod { static Mod* get(){static Mod m;return &m;}
template<class T>T getSettingValue(const char*){return T{};} };
void openSettingsPopup(Mod*){} bool customizedDeep(Mod*){return false;}
struct FLAlertLayer {static FLAlertLayer* create(const char*,const char*,const char*){return nullptr;} void show(){}};
struct Level {std::string m_levelName;};
struct PlayLayer {Level level;Level* m_level=&level;bool m_isPracticeMode=false;
static PlayLayer* get(){static PlayLayer p;return &p;}};
auto activeLayer(){return PlayLayer::get();}
struct Run {std::vector<int> inputs;};
struct Result {bool down=false,stale=false;double window=0;std::string tag;};
struct State {Run last;std::vector<Result> results;bool requestLibrary=false,wantProjection=false,soloPlayback=false;double lstar=0,linked=0;};
State& state(){static State x;return x;}
bool canResume(Level*,Run const&){return false;}
bool editorMode=false;bool inEditor(){return editorMode;}
int tiers(){return 12;}int tierOf(double){return 1;}
bool shownResult(Result){return true;}std::string tierShort(int){return "";}
ccColor3B tierColor(int){return {};}
void toggleAnalysis(){}void togglePlayback(){}void reanalyze(){}void analyzeGaps(){}
void framegapsReplay(){}void restoreMacro(){}void pathfinder(){}void quickAnalysis(){}
void optimizeMacro(){}void exportReport(){}void recordVideo(){}
std::vector<std::filesystem::path> listAnalyses(){return {"a","b","c","d","e"};}
std::string utf(std::filesystem::path p){return p.string();}
bool useAnalysis(std::filesystem::path,bool=true){return true;}void selectPrecision(std::string){}
enum class NotificationIcon {Info,Error};
struct Notification {static Notification* create(const char*,NotificationIcon){return nullptr;}void show(){}};
'''+part('struct Opt {','class MenuPopup')+r'''
struct Mock {
 static bool stageReplay(std::filesystem::path){return true;}static void playArchive(){}
 int m_menu=0;bool m_tools=false,m_categories=true;
 size_t m_analysisPage=0,m_optPage=0,m_optRow=0;
 std::string m_destination,m_inUse;
 struct Box {float x,y,w,h;};
 std::vector<Box> items;
 std::map<std::string,std::function<void()>> actions;
 void divider(float){}void run(void(*)()){}void change(Opt const&,int){}void later(){}
 void label(std::string,Point,float,ccColor3B={},float=320,float=.5,const char* =""){}
 void place(float x,float y,float w,float h){
   assert(x-w/2>=112 && x+w/2<=448 && y-h/2>=12 && y+h/2<=252);
   for(auto b:items)assert(std::abs(x-b.x)>=(w+b.w)/2+3 || std::abs(y-b.y)>=(h+b.h)/2+3);
   items.push_back({x,y,w,h});
 }
 int helps=0;
 void button(int,std::string t,Point p,float w,std::function<void()> f,const char* =""){
   place(p.x,p.y,w,21);actions[t]=f;if(t=="!")++helps;
 }
 void nativeButton(int,std::string,float x,float y,float w,float h,std::function<void()>,const char*,float){place(x,y,w,h);}
'''+part('    void home()','    void refreshMacros')+part('    void analyses()', '    void changed()')+part('    void options()', 'public:')+r'''
};
int main(){
 for(bool editor:{true,false})for(bool more:{true,false}){
   editorMode=editor;Mock m;m.m_tools=more;m.home();
   assert(m.items.size()>=5);m.items.clear();m.analyses();assert(m.items.size()==(editor?14:18));
 }
 Mock m;m.options();m.m_categories=false;
 int pages=0;
 do{
   m.items.clear();m.options();m.actions.at(">")();assert(++pages<50);
 }while(m.m_optPage || m.m_optRow);
 assert(m.helps==std::size(OPTIONS));
 for(int i=0;i<pages;++i){m.items.clear();m.options();m.actions.at("<")();}
 assert(!m.m_optPage && !m.m_optRow && m.helps==2*std::size(OPTIONS));
 for(float aspect:{4.f/3,16.f/10,16.f/9,21.f/9}){
   struct {float width,height;} win{320*aspect,320};
'''+part('        float fit=', '        if(fit<')+r'''
   assert(fit>0 && 460*fit<=win.width-23.99f && 290*fit<=win.height-21.99f);
 }
 std::cout<<pages<<" settings pages, "<<m.helps/2<<" help controls, 4 aspect ratios passed\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    source=Path(d)/'layout.cpp'
    source.write_text(cpp)
    subprocess.run(['g++','-std=c++23','-Isrc',source,'-o',d+'/layout'],check=True)
    subprocess.run([d+'/layout'],check=True)
