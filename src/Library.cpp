#include "Session.hpp"
#include <cstring>

using namespace geode::prelude;
namespace fs = std::filesystem;

// Analisis guardados como archivos (para usarlos en una copia del nivel) y reanudacion.
namespace afw {

static uint64_t runId(Run const& run) {
    uint64_t h = 1469598103934665603ull;
    for (auto const& in : run.inputs)
        for (int64_t v : {static_cast<int64_t>(std::llround(in.time * 16)), static_cast<int64_t>(in.button),
                          static_cast<int64_t>(in.p1 * 2 + in.down)})
            h = (h ^ static_cast<uint64_t>(v)) * 1099511628211ull;
    auto mod = Mod::get();
    auto text = fmt::format("v127|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", measureLimit(), mod->getSettingValue<std::string>("precision"),
        mod->getSettingValue<std::string>("subframe"), mod->getSettingValue<double>("cbf-up-to"),
        mod->getSettingValue<int64_t>("survive-frames"), mod->getSettingValue<int64_t>("margin-frames"),
        mod->getSettingValue<std::string>("release-mode"), mod->getSettingValue<bool>("until-next"),
        mod->getSettingValue<bool>("find-extra"), mod->getSettingValue<bool>("weird-patterns"));
    for (unsigned char c : text) h = (h ^ c) * 1099511628211ull;
    return h;
}

static fs::path resumePath(GJGameLevel* level) {
    return saveDir() / fmt::format("resume-{}-{}.json", level->m_levelID.value(), std::string(level->m_levelName).size());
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
    paths::encode(data,s.pathsByInput);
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
    if(header[3]>(data.size()-at)/sizeof(gaps::Range)) return false;
    auto macro=parseRun(root["macro"]);
    if(header[1]>=macro.inputs.size()) return false;
    s.macro=std::move(macro);
    s.index=header[1];
    parseResults(root);
    if(!s.results.empty() && root["unfinished"].asBool().unwrapOr(false)) s.results.pop_back();
    for(;begin<at;begin+=sizeof(gaps::Span)) {
        gaps::Span r{};
        std::memcpy(&r,data.data()+begin,sizeof(r));
        s.gapMap.add({float(r.x),r.low,1.f,r.high-r.low},r.safe!=0);
    }
    s.samples.resize(header[3]);
    if(header[3]) std::memcpy(s.samples.data(),data.data()+at,header[3]*sizeof(gaps::Range));
    s.pathsByInput=paths::decode(data,at+header[3]*sizeof(gaps::Range));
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
    write(dir / fmt::format("{} {}.json", name, std::time(nullptr)), root);
}

std::vector<fs::path> listAnalyses() {
    std::vector<std::pair<fs::file_time_type, fs::path>> found;
    std::error_code ec;
    for (auto const& e : fs::directory_iterator(saveDir() / "analyses", ec)) found.push_back({e.last_write_time(ec), e.path()});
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
    auto& s = state();
    s.cur = {};
    s.last = parseRun(root["macro"]);
    s.last.imported = true;
    s.results.clear();
    parseResults(root);
    s.savedHash = 0;
    save(layer->m_level, s.last);
    saveResults(layer->m_level);
    return true;
}

} // namespace afw
