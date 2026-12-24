#include "Session.hpp"
#include "Gdr.hpp"
#include "Report.hpp"
#include <Geode/utils/file.hpp>

using namespace geode::prelude;

namespace afw {

static void say(std::string const& text) {
    Notification::create(text, NotificationIcon::Info)->show();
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
    if (!layer || list.empty()) return say("Primero analiza el nivel");
    auto dir = saveDir();
    auto path = dir / fmt::format("reporte-{}{}.html", layer->m_level->m_levelID.value(), inEditor() ? "-editor" : "");
    if (!utils::file::writeString(utf(path), report(std::string(layer->m_level->m_levelName), state().lstar, list)))
        return say("No se pudo guardar el reporte");
    utils::file::openFolder(utf(dir));
    say("Reporte guardado");
}

// Toma el archivo mas nuevo de <save>/importar (.gdr2 o .gdr.json)
void importMacro() {
    auto layer = activeLayer();
    if (!layer || busy()) return;
    auto dir = saveDir() / "importar";
    (void) utils::file::createDirectoryAll(utf(dir));
    std::filesystem::path newest;
    std::filesystem::file_time_type when{};
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(dir, ec)) {
        auto ext = entry.path().extension();
        if (ext != ".gdr2" && ext != ".json") continue;
        auto t = entry.last_write_time(ec);
        if (newest.empty() || t > when) { newest = entry.path(); when = t; }
    }
    if (newest.empty()) {
        utils::file::openFolder(utf(dir));
        return say("Copia un .gdr2 o .gdr.json en esta carpeta y toca Importar");
    }

    Run run;
    double offset = Mod::get()->getSettingValue<int64_t>("import-offset");
    auto add = [&](double frame, double fps, int button, bool p2, bool down) {
        double time = std::max(0.0, frame * 240.0 / (fps > 0 ? fps : 240.0) + 1 + offset);
        Input in{time, button >= 1 && button <= 3 ? button : 1, !p2, down};
        in.hold = true;
        if (run.inputs.size() < 20000) run.inputs.push_back(in);
    };
    if (newest.extension() == ".gdr2") {
        auto data = utils::file::readBinary(utf(newest));
        if (!data) return say("No se pudo leer el archivo");
        auto bytes = data.unwrap();
        auto res = GdrReplay::importData(std::span<uint8_t>(bytes));
        if (res.isErr()) return say("GDR2 invalido");
        auto const& replay = res.unwrap();
        for (auto const& in : replay.inputs)
            add(static_cast<double>(in.frame), replay.framerate, in.button, in.player2, in.down);
    } else {
        auto res = utils::file::readJson(utf(newest));
        if (!res) return say("JSON invalido");
        auto root = res.unwrap();
        double fps = root["framerate"].asDouble().unwrapOr(240);
        for (auto const& in : root["inputs"])
            add(in["frame"].asDouble().unwrapOr(0), fps, static_cast<int>(in["btn"].asInt().unwrapOr(1)),
                in["2p"].asBool().unwrapOr(false), in["down"].asBool().unwrapOr(false));
    }
    if (run.inputs.empty()) return say("La macro no tiene inputs");
    std::stable_sort(run.inputs.begin(), run.inputs.end(),
        [](Input const& a, Input const& b) { return a.time < b.time; });
    run.end = static_cast<int>(run.inputs.back().time) + 240;
    run.completed = true;
    run.imported = true;

    auto& s = state();
    s.cur = {};
    s.last = run;
    s.results.clear();
    s.lstar = 0;
    s.markersDirty = true;
    save(layer->m_level, run);
    say(fmt::format("{} inputs importados. Reinicia y toca Analizar", run.inputs.size()));
}

void forgetImport() {
    auto& s = state();
    s.last = {};
    if (auto layer = activeLayer()) removeMacro(layer->m_level);
    say("Volves a usar tus intentos");
}

} // namespace afw
