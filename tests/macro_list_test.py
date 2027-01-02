"""Mock Win32 metadata, exercise the real discovery, ordering and duplicate removal."""
from pathlib import Path
import subprocess,tempfile
s=Path("src/Macros.cpp").read_text()
h=Path("src/Session.hpp").read_text()
cpp=r'''
#include <bits/stdc++.h>
namespace fs=std::filesystem;
namespace fmt{using std::format;}
std::string utf(fs::path p){return p.string();}
struct FILETIME{unsigned dwHighDateTime=0,dwLowDateTime=0;};
struct SYSTEMTIME{int wYear=2026,wMonth=5,wDay=4,wHour=22,wMinute=7;};
struct WIN32_FILE_ATTRIBUTE_DATA{
 FILETIME ftCreationTime;
 unsigned dwFileAttributes=0,nFileSizeHigh=0,nFileSizeLow=1;
};
constexpr int FILE_ATTRIBUTE_DIRECTORY=16,GetFileExInfoStandard=0;
bool GetFileAttributesExW(char const* path,int,WIN32_FILE_ATTRIBUTE_DATA* data){
 std::string p=path;
 data->ftCreationTime.dwLowDateTime=p.ends_with("new.gdr")?99:p.ends_with("missing.gdr")?0:3;
 data->nFileSizeLow=fs::file_size(p);
 return true;
}
bool FileTimeToSystemTime(FILETIME const*,SYSTEMTIME*){return true;}
bool SystemTimeToTzSpecificLocalTimeEx(void*,SYSTEMTIME const*,SYSTEMTIME*){return true;}
'''+h[h.index('struct FoundMacro'):h.index('enum class Mode')]+s[s.index('std::string lower'):s.index('} // namespace\n')]+r'''
int main(){
 fs::create_directory("Downloads");
 for(int i=0;i<5000;++i)std::ofstream("Downloads/"+std::to_string(i)+".gdr")<<"abc";
 std::ofstream("Downloads/new.gdr.crdownload")<<"abc";
 std::ofstream("Downloads/empty.gdr");
 std::ofstream("Downloads/macro-test.afw.json")<<"abc";
 std::ofstream("Downloads/missing.gdr")<<"abc";
 std::vector<FoundMacro> found;
 auto poll=[&]{scan("Downloads",0,found);};
 poll();assert(found.size()==5002);
 fs::rename("Downloads/new.gdr.crdownload","Downloads/new.gdr");
 fs::last_write_time("Downloads/new.gdr",fs::file_time_type::clock::now()-std::chrono::hours(240));
 poll();
'''+s[s.index('        std::sort(found'):s.index('        Loader::get()->queueInMainThread')]+r'''
 assert(found.size()==5003 && found.front().name=="new.gdr");
 assert(found.front().date=="2026-05-04 22:07" && found.back().date=="Date unavailable");
}
'''
with tempfile.TemporaryDirectory() as d:
 f=Path(d)/"scan.cpp"
 f.write_text(cpp)
 subprocess.run(["g++","-std=c++23",str(f),"-o",d+"/test"],check=True)
 subprocess.run(["./test"],cwd=d,check=True)
