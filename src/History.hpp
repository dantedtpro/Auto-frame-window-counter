#pragma once
#include <filesystem>
#include <chrono>
#include <fstream>
#include <algorithm>
#include <vector>
#include <string>
#include <map>
#include <set>

namespace afw::history {
namespace fs=std::filesystem;
// Publish only a fully closed, byte-verified file. Leave interrupted stages
// untouched and never replace a previous report.
inline bool publish(fs::path path,std::string const& data) {
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    if(ec || fs::exists(path,ec) || ec) return false;
    auto temp=path;
    temp+=".part";
    for(int n=1;fs::exists(temp,ec);++n) {
        if(n>100) return false;
        temp=path;temp+="."+std::to_string(n)+".part";
    }
    if(ec) return false;
    std::ofstream out(temp,std::ios::binary);
    out.write(data.data(),std::streamsize(data.size()));
    out.close();
    if(!out) return false;
    std::ifstream in(temp,std::ios::binary);
    std::string check(data.size(),'\0');
    if(!in.read(check.data(),std::streamsize(check.size())) || data!=check || in.peek()!=EOF) return false;
    in.close();
    if(fs::exists(path,ec)||ec) return false;
    fs::rename(temp,path,ec);
    return !ec;
}
// Only for the mutable active slot. Archived analyses remain append-only.
inline bool replaceSlot(fs::path const& slot,std::string const& data) {
    if(data.empty()) return false;
    auto stage=slot;
    stage+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".new";
    if(!publish(stage,data)) return false;
    std::error_code ec;
    fs::rename(stage,slot,ec);
    return !ec;
}
inline std::vector<fs::path> files(fs::path const& dir,bool& failed) {
    std::error_code ec;
    std::vector<fs::path> out;
    fs::directory_iterator i(dir,ec),end;
    if(ec && ec!=std::errc::no_such_file_or_directory) failed=true;
    while(!ec && i!=end) {
        auto ext=i->path().extension();
        if((ext==".json" || ext==".JSON") && i->is_regular_file(ec)) out.push_back(i->path());
        if(ec) failed=true;
        i.increment(ec);
        if(ec) failed=true;
    }
    return out;
}
inline std::string read(fs::path const& path) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    auto n=input.tellg();
    if(n<=0 || n>128*1024*1024) return {};
    std::string text(static_cast<std::size_t>(n),'\0');
    input.seekg(0);
    if(!input.read(text.data(),std::streamsize(text.size()))) return {};
    return text;
}
}
