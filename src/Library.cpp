#include "Session.hpp"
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
    auto text = fmt::format("v1380|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", measureLimit(), state().profile.empty()?mod->getSettingValue<std::string>("precision"):state().profile,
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
    return utils::file::writeString(utf(path), root.dump(matjson::NO_INDENTATION)).isOk();
}

// se guarda al salir o cancelar un analisis a medias
void saveResume(GJGameLevel* level) {
    auto& s = state();
    if (s.temporary || s.results.empty() || s.index >= s.macro.inputs.size()) return;
    auto root = analysisJson();
    root["id"] = std::to_string(s.runId);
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
    if(utils::file::writeBinary(utf(fs::path(file).replace_extension(".partial")),data).isOk())
        write(file,root);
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
    if(data.size()<sizeof(header)) return false;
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
    if(gaps::identity(macro)!=gaps::identity(s.macro) || macro.completed!=s.macro.completed || header[1]>=macro.inputs.size()) return false;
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
    (void) utils::file::createDirectoryAll(utf(dir));
    std::string name;
    for (char c : std::string(level->m_levelName)) name += std::isalnum(static_cast<unsigned char>(c)) || c == ' ' ? c : '_';
    auto root = analysisJson();
    root["macro"] = runJson(s.macro);
    auto mode=s.profile.empty()?Mod::get()->getSettingValue<std::string>("precision"):s.profile;
    root["profile"]=mode;
    root["modelVersion"]=1380;
    auto now=std::time(nullptr);
    char stamp[32]{};
    if(auto t=std::localtime(&now)) std::strftime(stamp,sizeof(stamp),"%Y-%m-%d %H-%M-%S",t);
    auto base=fmt::format("{} - {} - {}",name,mode,stamp);
    auto path=dir/(base+".json");
    std::error_code ec;
    for(int i=2;fs::exists(path,ec);++i) path=dir/fmt::format("{} ({}).json",base,i);
    if(ec || !write(path,root)) Notification::create("Analysis file could not be saved",NotificationIcon::Error)->show();
}

std::vector<fs::path> listAnalyses() {
    std::vector<std::pair<fs::file_time_type, fs::path>> found;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(saveDir() / "analyses", ec)) if(e.path().extension()==".json" && e.is_regular_file(ec)) found.push_back({e.last_write_time(ec), e.path()});
    std::sort(found.rbegin(), found.rend());
    std::vector<fs::path> out;
    for (auto& f : found) out.push_back(std::move(f.second));
    return out;
}

// carga macro y ventanas en el nivel actual (por ejemplo una copia)
bool useAnalysis(fs::path const& path) {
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
    save(layer->m_level, s.last);
    saveResults(layer->m_level);
    return true;
}

} // namespace afw
