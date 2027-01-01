#include "Session.hpp"
#include "MacroParse.hpp"
#include <Geode/loader/Dirs.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <cstdlib>
#include <thread>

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
    if (ext != ".json" || name.starts_with("macro-") || name.starts_with("analisis-")) return false;
    auto folder = lower(utf(p.parent_path()));
    return name.ends_with(".afw.json") || name.ends_with(".gdr.json") || name.ends_with(".mhr.json") || folder.find("macro") != std::string::npos ||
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

// fecha de creacion exacta del archivo
std::string createdOn(fs::path const& p) {
#ifdef GEODE_IS_WINDOWS
    WIN32_FILE_ATTRIBUTE_DATA data;
    FILETIME local;
    SYSTEMTIME t;
    if (GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &data) &&
        FileTimeToLocalFileTime(&data.ftCreationTime, &local) && FileTimeToSystemTime(&local, &t))
        return fmt::format("{:02}/{:02}/{} {:02}:{:02}", int(t.wDay), int(t.wMonth), int(t.wYear), int(t.wHour), int(t.wMinute));
#endif
    return "unknown date";
}

void scan(fs::path const& root, int depth, std::vector<FoundMacro>& out, std::chrono::steady_clock::time_point stop) {
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end && out.size() < 400 && std::chrono::steady_clock::now() < stop) {
        if (it.depth() >= depth) it.disable_recursion_pending();
        std::error_code e;
        if (it->is_regular_file(e) && looksLikeMacro(it->path())) {
            auto time = it->last_write_time(e);
            auto size = it->file_size(e);
            out.push_back({it->path(), utf(it->path().filename()), utf(it->path().parent_path().filename()), time,
                size, sourceOf(it->path()), typeOf(it->path()), createdOn(it->path())});
        }
        it.increment(ec);
    }
}

} // namespace

// Looks in the game folders, Downloads, Desktop and Documents, off the main thread.
void scanMacros(geode::Function<void(std::vector<FoundMacro>)> done) {
    std::vector<std::pair<fs::path, int>> roots = {
        {saveDir() / "importar", 3},
        {fs::path(dirs::getModsSaveDir().native()), 4},
        {fs::path(dirs::getGameDir().native()), 3},
    };
    if (auto home = std::getenv("USERPROFILE")) {
        fs::path base(home);
        for (auto sub : {"Downloads", "Desktop", "Documents"}) roots.push_back({base / sub, 3});
    }
    auto extra = Mod::get()->getSettingValue<std::string>("macro-folder");
    if (!extra.empty()) roots.insert(roots.begin(), {fs::path(std::u8string(extra.begin(), extra.end())), 4});

    auto latest=state().latestRoute;
    std::thread([roots = std::move(roots), done = std::move(done),latest]() mutable {
        std::vector<FoundMacro> found;
        // A full custom folder can consume the 400-file scan budget.
        // Always include the last verified export, even in that case.
        std::error_code ec;
        if(!latest.empty() && fs::is_regular_file(latest,ec)) {
            auto time=fs::last_write_time(latest,ec);
            auto size=fs::file_size(latest,ec);
            if(!ec) found.push_back({latest,utf(latest.filename()),utf(latest.parent_path().filename()),
                time,size,sourceOf(latest),typeOf(latest),createdOn(latest)});
        }
        for (auto const& [root, depth] : roots) {
            try {
                scan(root, depth, found, std::chrono::steady_clock::now() + std::chrono::milliseconds(1500));
            } catch(std::filesystem::filesystem_error const&) {
                // Disconnected drives or invalid paths do not invalidate
                // the macros already found in the remaining folders.
                continue;
            }
        }
        std::sort(found.begin(), found.end(), [&latest](FoundMacro const& a, FoundMacro const& b) {
            if((a.path==latest)!=(b.path==latest)) return a.path==latest;
            return a.time != b.time ? a.time > b.time : a.path < b.path;
        });
        found.erase(std::unique(found.begin(), found.end(),
            [](FoundMacro const& a, FoundMacro const& b) { return a.path == b.path; }), found.end());
        Loader::get()->queueInMainThread([found = std::move(found), done = std::move(done)]() mutable {
            done(std::move(found));
        });
    }).detach();
}

// Makes this file the run that will be analyzed.
bool useMacro(fs::path const& path) {
    auto layer = activeLayer();
    if (!layer || busy()) return false;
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
    auto parsed = macro::parse(data.unwrap(), lower(utf(path.filename())));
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
