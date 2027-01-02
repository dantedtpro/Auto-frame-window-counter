#include "Session.hpp"
#include "MacroParse.hpp"
#include <Geode/loader/Dirs.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <cstdlib>
#include <thread>
#include <set>
#ifdef GEODE_IS_WINDOWS
#include <commdlg.h>
#include <shlobj.h>
#endif

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace afw {
namespace {

void say(std::string const& text, NotificationIcon icon = NotificationIcon::Info) {
    Notification::create(text, icon)->show();
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool looksLikeMacro(fs::path const& p) {
    auto name = lower(utf(p.filename()));
    auto ext = lower(utf(p.extension()));
    for (auto e : {".gdr", ".gdr2", ".zbf", ".replay", ".kd", ".xbot"})
        if (ext == e) return true;
    if (ext != ".json")return false;
    if(name.ends_with(".afw.json") || name.ends_with(".gdr.json") || name.ends_with(".mhr.json"))return true;
    if(name.starts_with("macro-") || name.starts_with("analisis-")) return false;
    auto folder = lower(utf(p.parent_path()));
    return folder.find("macro") != std::string::npos ||
        folder.find("replay") != std::string::npos || folder.ends_with("importar");
}

// de donde viene: mod de Geode, carpeta conocida o nombre de carpeta
std::string sourceOf(fs::path const& p) {
    bool mods = false;
    for (auto const& part : p.parent_path()) {
        auto name = utf(part);
        if (mods) { // "eclipse.eclipse-menu" -> "Eclipse-menu"
            auto out = name.substr(name.find('.') == std::string::npos ? 0 : name.find('.') + 1);
            if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
            return out;
        }
        if (name == "mods") mods = true;
        if (name == "importar") return "Imported";
        if (name == "Downloads" || name == "Desktop" || name == "Documents") return name;
    }
    return utf(p.parent_path().filename());
}

std::string typeOf(fs::path const& p) {
    auto name = lower(utf(p.filename()));
    if (name.ends_with(".afw.json")) return "AFW";
    if (name.ends_with(".gdr.json")) return "GDR";
    if (name.ends_with(".mhr.json")) return "MHR";
    auto ext = utf(p.extension());
    if (ext.size() > 1) ext.erase(0, 1);
    for (auto& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return ext;
}

// Use one instant for both ordering and local display. A downloaded
// file can preserve the author's modification time.
void appendFile(fs::path const& p,std::vector<FoundMacro>& out) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&data) ||
       (data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))return;
    auto ft=data.ftCreationTime;
    auto stamp=(uint64_t(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;
    auto bytes=(uint64_t(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
    if(!bytes)return;
    SYSTEMTIME utc{},local{};
    std::string date="Date unavailable";
    if(stamp && FileTimeToSystemTime(&ft,&utc) &&
       SystemTimeToTzSpecificLocalTimeEx(nullptr,&utc,&local))
        date=fmt::format("{:04}-{:02}-{:02} {:02}:{:02}",int(local.wYear),int(local.wMonth),
                         int(local.wDay),int(local.wHour),int(local.wMinute));
    out.push_back({p,utf(p.filename()),utf(p.parent_path().filename()),stamp,bytes,
                   sourceOf(p),typeOf(p),std::move(date)});
}

void scan(fs::path const& root, int depth, std::vector<FoundMacro>& out) {
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        if (it.depth() >= depth) it.disable_recursion_pending();
        std::error_code e;
        if (it->is_regular_file(e) && looksLikeMacro(it->path())) {
            appendFile(it->path(),out);
        }
        it.increment(ec);
    }
}

} // namespace

fs::path browseMacro() {
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog);
    dialog.hwndOwner=GetActiveWindow();
    dialog.lpstrTitle=L"Open a macro";
    dialog.lpstrFilter=L"Macro files\0*.gdr;*.gdr2;*.json;*.zbf;*.replay;*.kd;*.xbot\0All files\0*.*\0";
    dialog.lpstrFile=file.data();
    dialog.nMaxFile=static_cast<DWORD>(file.size());
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
    if(GetOpenFileNameW(&dialog))return fs::path(file.data());
    if(CommDlgExtendedError())say("Could not open the file picker",NotificationIcon::Error);
    return {};
}

void scanMacros(geode::Function<void(std::vector<FoundMacro>)> done,fs::path picked) {
    std::vector<std::pair<fs::path,int>> roots={
        {saveDir()/"importar",3},
        {fs::path(dirs::getModsSaveDir().native()),4},
        {fs::path(dirs::getGameDir().native()),3}
    };
    auto extra=Mod::get()->getSettingValue<std::string>("macro-folder");
    if(!extra.empty())roots.insert(roots.begin(),{fs::path(std::u8string(extra.begin(),extra.end())),4});
    auto latest=state().latestRoute;
    std::thread([roots=std::move(roots),done=std::move(done),latest,picked]()mutable{
        std::vector<FoundMacro> found;
        auto known=[&](KNOWNFOLDERID const& id,bool first){
            PWSTR name=nullptr;
            if(SUCCEEDED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&name)) && name){
                if(first){
                    roots.insert(roots.begin(),{fs::path(name),2});
                }
                else roots.emplace_back(fs::path(name),2);
            }
            CoTaskMemFree(name);
        };
        known(FOLDERID_Downloads,true);
        known(FOLDERID_Desktop,false);
        known(FOLDERID_Documents,false);
        if(!picked.empty())appendFile(picked,found);
        if(!latest.empty())appendFile(latest,found);
        for (auto const& [root, depth] : roots) {
            try {
                scan(root, depth, found);
            } catch(std::filesystem::filesystem_error const&) {
                // Disconnected drives or invalid paths do not invalidate
                // the macros already found in the remaining folders.
                continue;
            }
        }
        std::sort(found.begin(), found.end(), [](FoundMacro const& a, FoundMacro const& b) {

            return a.time != b.time ? a.time > b.time : a.path < b.path;
        });
        std::set<fs::path> seen;
        std::erase_if(found,[&](auto const& f){return !seen.insert(f.path.lexically_normal()).second;});
        Loader::get()->queueInMainThread([found = std::move(found), done = std::move(done)]() mutable {
            done(std::move(found));
        });
    }).detach();
}

// Makes this file the run that will be analyzed.
bool useMacro(fs::path const& path) {
    auto layer = activeLayer();
    if (!layer || busy()) return false;
    std::error_code fileError;
    auto size=fs::file_size(path,fileError);
    if(fileError || !size){
        say(fileError?"File unavailable":"File is empty",NotificationIcon::Error);
        return false;
    }
    auto activate=[&](Run const& run) {
        if(selectVerifiedRoute(layer->m_level,run,runJson(run).dump(matjson::NO_INDENTATION))) return true;
        say("Could not save the macro. Previous selection kept.", NotificationIcon::Error);
        return false;
    };
    // Native optimized copies retain their fractional ticks and end point.
    // They already include the import offset.
    if (lower(utf(path.filename())).ends_with(".afw.json")) {
        auto res = utils::file::readJson(utf(path));
        if (!res) { say("Could not read AFW macro", NotificationIcon::Error); return false; }
        auto run = parseRun(res.unwrap());
        if (run.inputs.empty() || run.inputs.size() > 20000 || run.end <= 0 ||
            std::any_of(run.inputs.begin(),run.inputs.end(),[](Input const& i) {
                return i.button < 1 || i.button > 3 || !std::isfinite(i.time) || i.time < 0 || i.time > 1e8;
            }) || !std::is_sorted(run.inputs.begin(),run.inputs.end(),[](Input const& a,Input const& b){return a.time < b.time;})) {
            say("Invalid AFW macro", NotificationIcon::Error);
            return false;
        }
        run.imported = true;
        return activate(run);
    }
    auto data = utils::file::readBinary(utf(path));
    if (!data) { say("Could not read the file", NotificationIcon::Error); return false; }
    macro::Parsed parsed;
    try {parsed=macro::parse(std::move(data.unwrap()),lower(utf(path.filename())));}
    catch(std::exception const&){say("Invalid macro data",NotificationIcon::Error);return false;}
    if (!parsed.error.empty()) { say(parsed.error, NotificationIcon::Error); return false; }

    Run run;
    double offset = static_cast<double>(Mod::get()->getSettingValue<int64_t>("import-offset"));
    if(!macro::timeline(parsed,offset)) {
        say(parsed.actions.size()>20000?"Macro exceeds 20,000 inputs":"No usable input timeline",NotificationIcon::Error);
        return false;
    }
    for (auto const& a : parsed.actions) {
        Input in{a.frame,a.button,!a.p2,a.down};
        in.hold = true;
        run.inputs.push_back(in);
    }
    run.end = static_cast<int>(run.inputs.back().time) + 240;
    run.completed = true;
    run.imported = true;

    return activate(run);
}

void forgetImport() {
    auto& s = state();
    s.last = {};
    if (auto layer = activeLayer()) removeMacro(layer->m_level);
    say("Using your own attempts again");
}

std::vector<Click> clickList() {
    auto const& s = state();
    std::vector<Click> out;
    for (auto const& r : s.results)
        if (r.valid()) out.push_back({s.end > 0 ? r.time * 100.0 / s.end : 0.0, r.window, r.early, r.late, r.down, !r.p1});
    return out;
}

void exportReport() {
    auto layer = activeLayer();
    auto list = clickList();
    if (!layer || list.empty()) return say("Analyze the level first");
    auto dir = saveDir();
    auto path = dir / fmt::format("report-{}{}.html", layer->m_level->m_levelID.value(), inEditor() ? "-editor" : "");
    if (!utils::file::writeString(utf(path), report(std::string(layer->m_level->m_levelName), state().lstar, list)))
        return say("Could not save the report", NotificationIcon::Error);
    utils::file::openFolder(utf(dir));
    say("Report saved", NotificationIcon::Success);
}

} // namespace afw
