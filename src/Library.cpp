#include "Session.hpp"
#include "History.hpp"
#include <cstring>
#include <algorithm>
#include <ctime>

using namespace geode::prelude;
namespace fs = std::filesystem;

// Analisis guardados como archivos (para usarlos en una copia del nivel) y reanudacion.
namespace afw {

static uint64_t runId(Run const& run) {
    uint64_t h=gaps::identity(run);
    for(auto const& e:run.inputs) h=(h^e.practiceSeam)*1099511628211ull;
    h=(h^run.completed)*1099511628211ull;
    if(auto layer=activeLayer(); layer && layer->m_level) {
        // Unsaved editor changes are absent from GJGameLevel::m_levelString.
        if(inEditor()) h=(h^gaps::nameKey(LevelEditorLayer::get()->getLevelString()))*1099511628211ull;
        else {
            auto const& data=layer->m_level->m_levelString;
            h=(h^gaps::nameKey(std::string_view(data.data(),data.size())))*1099511628211ull;
        }
        h=(h^layer->m_level->m_twoPlayerMode)*1099511628211ull;
    }
    auto mod = Mod::get();
    auto text = fmt::format("v1490|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", measureLimit(), state().profile.empty()?mod->getSettingValue<std::string>("precision"):state().profile,
        mod->getSettingValue<std::string>("subframe"), mod->getSettingValue<double>("cbf-up-to"),
        mod->getSettingValue<int64_t>("survive-frames"), mod->getSettingValue<int64_t>("margin-frames"),
        mod->getSettingValue<std::string>("release-mode"), mod->getSettingValue<bool>("until-next"),
        mod->getSettingValue<bool>("find-extra"), mod->getSettingValue<bool>("weird-patterns"));
    for(auto key:{"flex-flight","adapt-next","rejoin","checkpoints","fix-macros","route","chain"})
        text+=mod->getSettingValue<bool>(key)?"1":"0";
    for (unsigned char c : text) h = (h ^ c) * 1099511628211ull;
    return h;
}

static fs::path resumePath(GJGameLevel* level) {
    return saveDir() / fmt::format("resume-{}-{}.json", level->m_levelID.value(), gaps::nameKey(std::string(level->m_levelName)));
}

static bool write(fs::path const& path, matjson::Value const& root) {
    return history::replaceSlot(path,root.dump(matjson::NO_INDENTATION));
}

// se guarda al salir o cancelar un analisis a medias
void saveResume(GJGameLevel* level) {
    auto& s = state();
    if (s.temporary || s.results.empty() || s.index >= s.macro.inputs.size()) return;
    auto root = analysisJson();
    root["id"] = std::to_string(s.runId);
    root["measuredId"]=std::to_string(runId(s.macro));
    root["next"] = s.macro.inputs[s.index].time;
    root["macro"] = runJson(s.macro);
    // The current press is appended before the omission, buffer and hold
    // checks. On resume it will be measured again, even in a simultaneous pair.
    root["index"]=static_cast<int64_t>(s.index);
    root["unfinished"]=s.phase==1 || s.phase==2 || s.phase==8 || s.phase==10;
    auto spans=s.gapMap.finish();
    uint64_t header[]={s.runId,s.index,spans.size(),s.samples.size()};
    ByteVector data;
    auto append=[&](void const* p,size_t n){
        if(!n) return;
        auto at=data.size();
        data.resize(at+n);
        std::memcpy(data.data()+at,p,n);
    };
    append(header,sizeof(header));
    append(spans.data(),spans.size()*sizeof(gaps::Span));
    append(s.samples.data(),s.samples.size()*sizeof(gaps::Range));
    auto file=resumePath(level);
    auto payload=std::string(reinterpret_cast<char const*>(data.data()),data.size());
    root["partialKey"]=std::to_string(gaps::nameKey(payload));
    if(!history::replaceSlot(fs::path(file).replace_extension(".partial"),payload) || !write(file,root))
        Notification::create("Could not save analysis progress",NotificationIcon::Error)->show();
}

void clearResume(GJGameLevel* level) {
    std::error_code ec;
    fs::remove(resumePath(level), ec);
    fs::remove(resumePath(level).replace_extension(".partial"),ec);
}

bool canResume(GJGameLevel* level, Run const& run) {
    auto res = utils::file::readJson(utf(resumePath(level)));
    std::error_code ec;
    return fs::exists(resumePath(level).replace_extension(".partial"),ec) && res && res.unwrap()["id"].asString().unwrapOr("") == std::to_string(runId(run));
}

// al arrancar: si es la misma macro, sigue donde quedo
bool resumeAnalysis(GJGameLevel* level) {
    auto& s = state();
    s.runId = runId(s.macro);
    if(s.libraryRun) return false;
    auto res = utils::file::readJson(utf(resumePath(level)));
    if (s.temporary || !res) return false;
    auto root = res.unwrap();
    if (root["id"].asString().unwrapOr("") != std::to_string(s.runId)) return false;
    auto partial=utils::file::readBinary(utf(resumePath(level).replace_extension(".partial")));
    if(!partial) return false;
    auto const& data=partial.unwrap();
    uint64_t header[4]{};
    if(data.size()<sizeof(header) || root["partialKey"].asString().unwrapOr("")!=
       std::to_string(gaps::nameKey(std::string_view(reinterpret_cast<char const*>(data.data()),data.size())))) return false;
    std::memcpy(header,data.data(),sizeof(header));
    if(header[0]!=s.runId || header[1]!=static_cast<uint64_t>(root["index"].asInt().unwrapOr(-1))) return false;
    size_t at=sizeof(header);
    if(header[2]>(data.size()-at)/sizeof(gaps::Span)) return false;
    size_t begin=at;
    at+=header[2]*sizeof(gaps::Span);
    if(header[3]>(data.size()-at)/sizeof(gaps::Range) ||
       at+header[3]*sizeof(gaps::Range)!=data.size()) return false;
    // Reject inconsistent data before mutating any current analysis.
    for(size_t pos=begin;pos<at;pos+=sizeof(gaps::Span)) {
        gaps::Span r{};
        std::memcpy(&r,data.data()+pos,sizeof(r));
        if(!gaps::validSpan(r)) return false;
    }
    for(size_t pos=at;pos<data.size();pos+=sizeof(gaps::Range)) {
        gaps::Range r{};
        std::memcpy(&r,data.data()+pos,sizeof(r));
        if(!gaps::validSample(r)) return false;
    }
    auto macro=parseRun(root["macro"]);
    // The source ID above binds the original level, inputs and profile.
    // Alignment, a native finish or death may have changed the measured run.
    if(header[1]>=macro.inputs.size() || macro.end<=0 ||
       root["measuredId"].asString().unwrapOr("")!=std::to_string(runId(macro)) ||
       root["next"].asDouble().unwrapOr(-1.)!=macro.inputs[header[1]].time) return false;
    s.macro=std::move(macro);
    s.index=header[1];
    parseResults(root);
    if(!s.results.empty() && root["unfinished"].asBool().unwrapOr(false)) s.results.pop_back();
    for(;begin<at;begin+=sizeof(gaps::Span)) {
        gaps::Span r{};
        std::memcpy(&r,data.data()+begin,sizeof(r));
        s.gapMap.restore(r);
    }
    s.samples.resize(header[3]);
    if(header[3]) std::memcpy(s.samples.data(),data.data()+at,header[3]*sizeof(gaps::Range));
    return true;
}

void storeAnalysis(GJGameLevel* level) {
    auto& s = state();
    if (s.temporary || s.results.empty()) return;
    auto dir = saveDir() / "analyses";
    auto backup=configDir()/"analysis-backups";
    (void) utils::file::createDirectoryAll(utf(dir));
    std::string name;
    for (char c : std::string(level->m_levelName)) name += std::isalnum(static_cast<unsigned char>(c)) || c == ' ' ? c : '_';
    if(name.empty()) name="Level";
    name.resize(std::min<size_t>(name.size(),64));
    auto root = analysisJson();
    root["macro"] = runJson(s.macro);
    auto mode=s.profile.empty()?Mod::get()->getSettingValue<std::string>("precision"):s.profile;
    root["profile"]=mode;
    root["modelVersion"]=1490;
    auto now=std::time(nullptr);
    char stamp[32]{};
    if(auto t=std::localtime(&now)) std::strftime(stamp,sizeof(stamp),"%Y-%m-%d %H-%M-%S",t);
    auto base=fmt::format("{} - {} - {}",name,mode,stamp);
    auto path=dir/(base+".json");
    std::error_code ec;
    for(int i=2;i<10000;++i) {
        if(!fs::exists(path,ec) && (ec || !fs::exists(backup/path.filename(),ec))) break;
        path=dir/fmt::format("{} ({}).json",base,i);
    }
    auto data=root.dump(matjson::NO_INDENTATION);
    bool primary=history::publish(path,data);
    bool second=history::publish(backup/path.filename(),data);
    if(!primary || !second)
        Notification::create(!primary && !second?"Analysis archive failed. Check folder access and free space.":
            "Analysis saved in one folder only. Check backup access.",NotificationIcon::Error)->show();
}

std::vector<fs::path> listAnalyses() {
    auto dir=saveDir()/"analyses",backup=configDir()/"analysis-backups";
    bool error=false;
    std::map<fs::path,fs::path> reports;
    std::set<std::string> known;
    // Validate once per file revision, including legacy archives without a model ID.
    struct Info {fs::file_time_type time;std::uintmax_t size;std::string key;bool ok;};
    static std::map<fs::path,Info> cache;
    auto inspect=[&](fs::path const& file)->Info {
        std::error_code ec;
        auto time=fs::last_write_time(file,ec);
        if(ec) {error=true;return {};}
        auto size=fs::file_size(file,ec);
        if(ec) {error=true;return {};}
        auto it=cache.find(file);
        if(it!=cache.end() && it->second.time==time && it->second.size==size) return it->second;
        auto json=utils::file::readJson(utf(file));
        if(!json) {error=true;return {};}
        auto root=json.unwrap();
        auto gen=root["gapGeneration"].asString().unwrapOr("");
        if(gen.size()>20 || gen.find_first_not_of("0123456789")!=std::string::npos) gen.clear();
        bool valid=root["results"].isArray() && root["results"].size() &&
            ((root["macro"].isObject() && root["macro"]["inputs"].isArray()) || (root["sourceRun"].isObject() && root["sourceRun"]["inputs"].isArray()));
        return cache[file]={time,size,gen,valid};
    };
    for(auto const& folder:{dir,backup,configDir()/"analyses"}) {
        for(auto const& file:history::files(folder,error)) {
            auto name=file.filename();
            if(reports.contains(name)) continue;
            auto info=inspect(file);
            if(!info.ok) {error=true;continue;}
            if(!info.key.empty() && info.key!="0") known.insert(info.key);
            reports[name]=file;
            auto other=(folder==dir?backup:dir)/name;
            std::error_code ec;
            if(!fs::exists(other,ec)) {
                auto data=history::read(file);
                if(data.empty() || !history::publish(other,data)) error=true;
                else fs::last_write_time(other,info.time,ec);
            }
        }
    }
    // A level summary is recoverable only if it contains its original input stream.
    for(auto const& file:history::files(saveDir(),error)) {
        if(!utf(file.filename()).starts_with("analisis-")) continue;
        auto info=inspect(file);
        if(!info.ok || known.contains(info.key)) continue;
        auto id=(info.key.empty() || info.key=="0")?std::to_string(info.time.time_since_epoch().count()):info.key;
        auto name=fmt::format("Recovered {} - {}.json",utf(file.stem()).substr(9,50),id);
        if(reports.contains(name)) continue;
        auto data=history::read(file);
        if(data.empty()) {error=true;continue;}
        bool a=history::publish(dir/name,data),b=history::publish(backup/name,data);
        if(!a || !b) error=true;
        reports[name]=a?dir/name:b?backup/name:file;
        cache[reports[name]]=info;
    }
    std::vector<std::pair<fs::file_time_type,fs::path>> found;
    for(auto const& [name,file]:reports) found.emplace_back(cache.at(file).time,file);
    std::sort(found.rbegin(),found.rend());
    std::vector<fs::path> out;
    for(auto const& item:found) out.push_back(item.second);
    if(error) Notification::create("Some analysis files could not be read or backed up",NotificationIcon::Error)->show();
    return out;
}

// carga macro y ventanas en el nivel actual (por ejemplo una copia)
bool useAnalysis(fs::path const& path,bool persist) {
    auto layer = activeLayer();
    auto res = utils::file::readJson(utf(path));
    if (!layer || busy() || !res) return false;
    auto root = res.unwrap();
    if(!root["results"].isArray() || !root["results"].size()) return false;
    if(!root["macro"].isObject() && root["sourceRun"].isObject()) root["macro"]=root["sourceRun"];
    if(!root["macro"].isObject() || !root["macro"]["inputs"].isArray()) return false;
    auto const& inputs=root["macro"]["inputs"];
    if(inputs.size()==0 || inputs.size()>20000) return false;
    for(auto const& edge:inputs)
        if(!edge.isObject() || !edge.contains("t") || !edge.contains("d") || !edge["t"].isNumber() || !edge["d"].isBool()) return false;
    for(auto const& r:root["results"]) {
        if(!r.isObject() || !r.contains("t") || !r.contains("w") || !r["t"].isNumber() || !r["w"].isNumber()) return false;
        auto time=r["t"].asDouble().unwrapOr(-1.);
        if(!std::isfinite(time) || time<0 || time>1.e8) return false;
    }
    auto run=parseRun(root["macro"]);
    if(run.inputs.empty() || run.inputs.size()!=inputs.size() || run.end<=0 ||
       !std::is_sorted(run.inputs.begin(),run.inputs.end(),[](auto const& a,auto const& b){return a.time<b.time;}) ||
       std::any_of(run.inputs.begin(),run.inputs.end(),[](auto const& i){
           return !std::isfinite(i.time) || i.time<0 || i.time>1.e8 || i.button<1 || i.button>3;
       })) return false;
    auto& s = state();
    s.cur = {};
    s.temporary=s.wantTemporary=false;
    s.last = std::move(run);
    s.last.imported = true;
    s.results.clear();
    parseResults(root);
    s.analyzed=s.last;
    if(s.gapKey!=gaps::identity(s.last)) projClear();
    s.savedHash = 0;
    if(persist){
        save(layer->m_level, s.last);
        saveResults(layer->m_level);
    }
    return true;
}

} // namespace afw
