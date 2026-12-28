#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace afw::video {
// Only quoted local drive paths may enter the Windows command interpreter.
// Reject variable expansion even inside double quotes.
inline bool safe(std::string_view path) {
    if (path.size()<4 || path[1]!=':' || (path[2]!='/' && path[2]!='\\')) return false;
    if (!((path[0]>='A' && path[0]<='Z') || (path[0]>='a' && path[0]<='z'))) return false;
    if (path.find(':',2)!=path.npos || path.find_first_of("\"%!")!=path.npos) return false;
    for(unsigned char c:path) if(c<32) return false;
    return path.back()!='/' && path.back()!='\\';
}
inline std::string localFile(std::filesystem::path const& path) {
    std::error_code ec;
    auto full=std::filesystem::absolute(path,ec);
    if(ec || !safe(full.string()) || !std::filesystem::is_regular_file(full,ec)) return {};
    return full.string();
}
}
