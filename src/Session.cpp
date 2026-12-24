#include "Session.hpp"
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <algorithm>

using namespace geode::prelude;

namespace afw {

State& state() { static State s; return s; }

static std::filesystem::path macroPath(GJGameLevel* level);

static std::string fileKey(GJGameLevel* level);

static void notify(std::string const& text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

void startAttempt() {
    auto& s = state();
    s.tick = 0; s.from = 0; s.accum = 0; s.next = 0;
    for (auto& r : s.results) r.hit = false;
    s.dead = s.completed = s.partial = false; s.deathTick = -1;
    s.pending[0].clear(); s.pending[1].clear();
    if (s.mode == Mode::Record) { s.cur = {}; s.feedback.clear(); }
}

void closeAttempt(bool completed) {
    auto& s = state();
    if (s.mode != Mode::Record || s.partial || s.last.imported || s.cur.inputs.empty()) return;
    s.cur.end = s.tick;
    s.cur.completed = completed;
    if (inEditor() || s.last.inputs.empty() || s.cur.end >= s.last.end) s.last = s.cur;
    s.cur = {};
    if (inEditor()) s.fresh = true;
}

static void judge(Input const& in) {
    auto& s = state();
    if (!Mod::get()->getSettingValue<bool>("feedback")) return;
    Result* best = nullptr;
    for (auto& r : s.results) {
        if (!r.valid() || r.button != in.button || r.p1 != in.p1 || r.down != in.down) continue;
        if (!best || std::abs(r.time - in.time) < std::abs(best->time - in.time)) best = &r;
    }
    if (!best || std::abs(best->time - in.time) > 24) return;
    double d = in.time - best->time;
    best->habit.add(d);
    best->hit = true;
    bool ok = d >= -best->early - 1e-3 && d <= best->late + 1e-3;
    double out = d > best->late ? d - best->late : -best->early - d;
    s.feedback = ok ? fmt::format("{:+.2f}f OK", d)
        : fmt::format("{:.2f}f {}, {:.2f}f OUT", std::abs(d), d > 0 ? "late" : "early", out) ;
}

// Por que moriste, comparando con las ventanas medidas
void deathReport() {
    auto& s = state();
    if (!Mod::get()->getSettingValue<bool>("death-report")) return;
    if (s.results.empty()) { s.feedback = "Analyze the level to see why you die"; return; }
    int n = 0;
    for (auto const& r : s.results) {
        ++n;
        if (r.valid() && r.down && !r.hit && r.time >= s.from && r.time + r.late < s.tick) {
            s.feedback = fmt::format("Missed click #{} (window closed {:.0f}f ago)",
                n, s.tick - r.time - r.late);
            return;
        }
    }
    if (s.feedback.ends_with("OUT")) s.feedback = "Died: " + s.feedback;
    else s.feedback = "Your clicks were inside the window";
}

void record(GJBaseGameLayer* layer, bool down, int button, bool p1) {
    auto& s = state();
    if (s.mode != Mode::Record || s.dead || s.cur.inputs.size() >= 20000) return;
    int tick = s.tick;
    double frac = s.fullStep > 0 ? s.accum / s.fullStep : 0;
    if (frac > 0.999) { ++tick; frac = 0; }
    Input in{tick + frac, button, p1, down};
    if (auto pl = p1 ? layer->m_player1 : layer->m_player2) {
        in.x = pl->getPositionX(); in.y = pl->getPositionY();
        in.hold = pl->m_isShip || pl->m_isDart || pl->m_isRobot || pl->m_isSwing;
    }
    s.cur.inputs.push_back(in);
    judge(in);
}

static void send(GJBaseGameLayer* layer, Input const& in) {
    auto& s = state();
    if (s.mode == Mode::Analyze && (s.phase == 5 || (s.phase == 0 && s.search && s.search->offset == 0))) {
        for (auto& m : s.macro.inputs) {
            if (m.time != in.time || m.button != in.button || m.p1 != in.p1 || m.down != in.down) continue;
            if (auto pl = in.p1 ? layer->m_player1 : layer->m_player2) {
                m.x = pl->getPositionX(); m.y = pl->getPositionY();
                m.hold = pl->m_isShip || pl->m_isDart || pl->m_isRobot || pl->m_isSwing;
            }
            break;
        }
    }
    s.injecting = true;
    layer->handleButton(in.down, in.button, in.p1);
    s.injecting = false;
}

// Se llama al empezar cada frame de fisica
void inject(GJBaseGameLayer* layer) {
    auto& s = state();
    while (s.next < s.queue.size() && static_cast<int>(s.queue[s.next].time) <= s.tick) {
        auto const& in = s.queue[s.next++];
        if (in.time - s.tick > 1e-6) s.pending[in.p1 ? 0 : 1].push_back(in);
        else send(layer, in);
    }
}

// Corre dentro de PlayerObject::update (ver Hooks.cpp)
void sendPending(GJBaseGameLayer* layer, Input const& in) { send(layer, in); }

bool inEditor() { return !PlayLayer::get() && LevelEditorLayer::get(); }

GJBaseGameLayer* activeLayer() {
    if (auto pl = PlayLayer::get()) return pl;
    return LevelEditorLayer::get();
}

// En el editor "reiniciar" es parar y volver a probar (boton de arriba a la izquierda)
static void stopPlaytest() {
    auto editor = LevelEditorLayer::get();
    if (editor && editor->m_playbackMode != PlaybackMode::Not)
        editor->m_editorUI->onStopPlaytest(nullptr);
}

void restart() {
    auto& s = state();
    s.resetting = true;
    if (auto pl = PlayLayer::get()) pl->resetLevel();
    else if (auto editor = LevelEditorLayer::get()) {
        stopPlaytest();
        editor->m_editorUI->onPlaytest(nullptr);
        FMODAudioEngine::sharedEngine()->stopAllMusic(true);
    }
    s.resetting = false;
}

static void beginBusy(Mode mode) {
    auto& s = state();
    s.mode = mode;
    if (inEditor()) {
        auto objects = LevelEditorLayer::get()->m_objectLayer;
        s.camera = objects->getPosition();
        s.zoom = objects->getScale();
    }
    if (auto pl = PlayLayer::get()) {
        s.oldTest = pl->m_isTestMode;
        pl->m_isTestMode = true;  // sin progreso
        s.attempts = pl->m_level->m_attempts.value();
        s.jumps = pl->m_level->m_jumps.value();
        s.clicks = pl->m_level->m_clicks.value();
    }
}

void stopBusy(char const* msg) {
    auto& s = state();
    if (!busy()) return;
    finishVideo();
    fastClear();
    s.search.reset();
    s.queue.clear();
    if (auto pl = PlayLayer::get()) {
        pl->m_level->m_attempts = s.attempts;
        pl->m_level->m_jumps = s.jumps;
        pl->m_level->m_clicks = s.clicks;
        pl->m_isTestMode = s.oldTest;
        restart();
    } else {
        s.resetting = true;
        stopPlaytest();
        s.resetting = false;
        if (auto editor = LevelEditorLayer::get()) {
            editor->m_objectLayer->setPosition(s.camera);
            editor->m_objectLayer->setScale(s.zoom);
        }
    }
    if (s.hidden) {
        if (auto layer = activeLayer()) layer->m_objectLayer->setVisible(true);
        s.hidden = false;
    }
    s.introLeft = 0;
    s.mode = Mode::Record;
    startAttempt();
    s.markersDirty = true;
    updatePrecision();
    if (msg) notify(msg);
}

// Busca el proximo input medible y arma su busqueda
static void makeSearch(size_t index);

// siguiente (o release) del mismo boton y jugador; size() si no hay
static size_t find(size_t from, bool down) {
    auto const& in = state().macro.inputs;
    for (size_t i = from + 1; i < in.size(); ++i)
        if (in[i].p1 == in[from].p1 && in[i].button == in[from].button && in[i].down == down) return i;
    return in.size();
}

static bool prepare() {
    auto& s = state();
    auto const& in = s.macro.inputs;
    bool releases = Mod::get()->getSettingValue<bool>("releases");
    bool skipTap = Mod::get()->getSettingValue<bool>("skip-tap-releases");
    while (s.index < in.size() && !in[s.index].down && (!releases || (skipTap && !in[s.index].hold))) ++s.index;
    if (s.index >= in.size()) return false;

    s.phase = 0;
    makeSearch(s.index);
    return true;
}

static void makeSearch(size_t index) {
    auto& s = state();
    auto const& in = s.macro.inputs;
    auto const& me = in[index];
    double prev = 0, after = s.macro.end;
    for (size_t i = 0; i < in.size(); ++i) {
        if (i == index || in[i].p1 != me.p1 || in[i].button != me.button) continue;
        if (i < index) prev = in[i].time;
        else { after = in[i].time; break; }
    }
    auto precision = Mod::get()->getSettingValue<std::string>("precision");
    auto mode = precision == "Fast" ? Precision::Fast
              : precision == "Max" ? Precision::Max : Precision::Normal;
    int cap = static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-window")) * s.div;
    int lo = std::max(-cap, static_cast<int>(std::ceil((prev - me.time) * s.div + 0.5)));
    int hi = std::min(cap, static_cast<int>(std::floor((after - me.time) * s.div - 0.5)));
    s.search.emplace(std::min(lo, 0), std::max(hi, 0), cap, mode);
}

static int deadline() {
    auto& s = state();
    int last = s.macro.completed ? s.macro.end : s.macro.end - 1;
    if (s.phase >= 4) return s.phase == 3 ? std::min(s.goal, last) : last;
    if (s.phase == 3) return std::min(s.goal, last);
    auto const& in = s.macro.inputs;
    bool untilNext = Mod::get()->getSettingValue<bool>("until-next");
    int extra = static_cast<int>(Mod::get()->getSettingValue<int64_t>("survive-frames"));
    size_t i = s.phase == 2 ? s.follow : s.index;
    double from = in[i].time;
    if (s.phase == 1) {
        size_t n = find(s.index, true);
        from = n < in.size() ? in[n].time : s.macro.end;
    } else if (untilNext && i + 1 < in.size()) from = in[i + 1].time;
    int target = static_cast<int>(from) + extra;
    // no se puede exigir mas de lo que llego el run original
    return std::min(target, s.macro.completed ? target : s.macro.end - 1);
}

static constexpr int ALIGN[] = {0, -1, 1, -2, 2};

static void shiftMacro(std::vector<Input>& list, double frames) {
    for (auto& in : list) in.time = std::max(0.0, in.time + frames);
}

// state after the offset search: reference pass (fast start) or straight to measuring
static void afterAlign() {
    auto& s = state();
    s.phase = PlayLayer::get() && Mod::get()->getSettingValue<bool>("fast-start") ? 5 : 0;
}

static void launch() {
    auto& s = state();
    s.queue = s.macro.inputs;
    if (s.phase == 6) shiftMacro(s.queue, ALIGN[s.align]);
    auto shift = [&](size_t i, int units) {
        auto& t = s.queue[i].time;
        t = std::max(0.0, t + static_cast<double>(units) / s.div);
    };
    if (s.phase == 0 && !fastChecking()) shift(s.index, s.search->offset);
    if (s.phase == 2) {
        shift(s.index, s.cands[s.counts.size()]);
        shift(s.follow, s.search->offset);
    }
    if (s.phase == 3) {
        auto const f = s.fixes[s.fix];
        size_t release = find(s.culprit, false);
        if (f.kind == 1) {
            if (release < s.queue.size()) s.queue.erase(s.queue.begin() + release);
            s.queue.erase(s.queue.begin() + s.culprit);
        } else {
            s.queue[s.culprit].time = std::max(0.0, s.queue[s.culprit].time + f.press);
            if (release < s.queue.size())
                s.queue[release].time = f.kind == 2 ? s.queue[s.culprit].time + 1 : s.queue[release].time + f.release;
        }
    }
    if (s.phase == 1) { // sin este click ni su release
        size_t release = find(s.index, false);
        if (release < s.queue.size()) s.queue.erase(s.queue.begin() + release);
        s.queue.erase(s.queue.begin() + s.index);
    }
    std::stable_sort(s.queue.begin(), s.queue.end(),
        [](Input const& a, Input const& b) { return a.time < b.time; });
    fastRestart();
}

// arranca la busqueda de ruta si tiene sentido
static void startRepair() {
    auto& s = state();
    s.fixes.clear();
    int range = static_cast<int>(Mod::get()->getSettingValue<int64_t>("repair-range"));
    for (int k = 1; k <= range; ++k)
        for (double o : {double(k), double(-k)}) {
            s.fixes.push_back({o, o, 0});   // mover el click entero
            s.fixes.push_back({0, o, 0});   // hold mas largo o corto
            s.fixes.push_back({o, 0, 0});
        }
    s.fixes.push_back({0, 0, 2});
    s.fixes.push_back({0, 0, 1});
    s.fix = 0;
    s.phase = 3;
}

// prueba un arreglo; al terminar vuelve a correr todo para buscar la siguiente muerte
static void repairStep(bool survived) {
    auto& s = state();
    auto& in = s.macro.inputs;
    auto const f = s.fixes[s.fix];
    size_t release = find(s.culprit, false);
    if (!survived) {
        if (++s.fix < s.fixes.size()) return;
        s.broken = in[s.culprit].time; // sin solucion
    } else if (f.kind == 1) {
        if (release < in.size()) in.erase(in.begin() + release);
        in.erase(in.begin() + s.culprit);
    } else {
        in[s.culprit].time += f.press;
        if (release < in.size()) in[release].time = f.kind == 2 ? in[s.culprit].time + 1 : in[release].time + f.release;
        s.moved.push_back({in[s.culprit].time, f.press});
    }
    s.phase = survived && ++s.repairs < 20 ? 4 : 0;
    if (s.phase == 0 && !prepare()) s.phase = -1;
}

// corre la macro entera; si muere, el culpable es el ultimo press antes de morir
static void checkStep(bool died) {
    auto& s = state();
    if (died) {
        auto const& in = s.macro.inputs;
        size_t found = in.size();
        for (size_t i = 0; i < in.size() && in[i].time <= s.deathTick; ++i)
            if (in[i].down) found = i;
        if (found < in.size()) {
            s.culprit = found;
            s.goal = s.deathTick + static_cast<int>(Mod::get()->getSettingValue<int64_t>("survive-frames"));
            startRepair();
            return;
        }
    }
    s.phase = 0;
    if (!prepare()) s.phase = -1;
}

static void finish(GJBaseGameLayer* layer);

static bool startRoute() {
    auto& s = state();
    auto const& r = s.results.back();
    int samples = static_cast<int>(Mod::get()->getSettingValue<int64_t>("note-samples"));
    if (r.extra || (samples < 2 && !Mod::get()->getSettingValue<bool>("route") && !Mod::get()->getSettingValue<bool>("chain")))
        return false;
    s.follow = find(s.index, true);
    if (s.follow >= s.macro.inputs.size()) return false;
    int early = static_cast<int>(std::lround(r.early * s.div));
    int late = static_cast<int>(std::lround(r.late * s.div));
    if (early + late == 0) return false;
    samples = std::max(samples, 2);
    s.cands = {0}; // referencia; el resto reparte la ventana en partes iguales
    for (int k = 0; k < samples; ++k)
        s.cands.push_back(static_cast<int>(std::lround(-early + (early + late) * (k / double(samples - 1)))));
    s.counts.clear();
    s.phase = 2;
    makeSearch(s.follow);
    return true;
}

static Run const& bestRun(GJBaseGameLayer* layer) {
    auto& s = state();
    if (!s.partial && !s.last.imported && !s.cur.inputs.empty()) { s.cur.end = s.tick;
        if (inEditor() || s.last.inputs.empty() || s.cur.end >= s.last.end) s.last = s.cur;
    }
    if (s.last.inputs.empty()) s.last = load(layer->m_level);
    return s.last;
}

static bool canStart(GJBaseGameLayer* layer) {
    if (!layer) { notify("Open a level or the editor"); return false; }
    auto pl = PlayLayer::get();
    if (pl && pl->m_isPracticeMode) { notify("Leave practice mode"); return false; }
    state().macro = bestRun(layer);
    if (state().macro.inputs.empty()) { notify("No run yet: play once or pick a macro"); return false; }
    return true;
}

void toggleAnalysis() {
    auto& s = state();
    if (busy()) return stopBusy("Cancelled");
    auto layer = activeLayer();
    if (!canStart(layer)) return;
    save(layer->m_level, s.macro);
    auto sub = Mod::get()->getSettingValue<std::string>("subframe");
    s.div = sub == "1/2" ? 2 : sub == "1/4" ? 4 : sub == "1/8" ? 8 : sub == "1/16" ? 16 : 1;
    s.results.clear();
    s.notes.clear();
    s.old.clear();
    s.moved.clear();
    s.broken = -1;
    s.canRepair = false;
    s.pendingShift = 0;
    s.index = 0;
    s.end = s.macro.end;
    s.feedback.clear();
    s.started = std::chrono::steady_clock::now();
    beginBusy(Mode::Analyze);
    if (!inEditor() && Mod::get()->getSettingValue<bool>("hide-level")) {
        layer->m_objectLayer->setVisible(false);
        s.hidden = true;
    }
    if (!prepare()) return stopBusy("Nothing to measure");
    fastClear();
    if (PlayLayer::get() && Mod::get()->getSettingValue<bool>("fast-start")) s.phase = 5;
    s.autoReplay = !inEditor() && Mod::get()->getSettingValue<bool>("auto-replay");
    if (s.macro.imported) {
        s.phase = 6;
        s.align = 0;
        s.bestTick = -1;
        s.end = s.macro.end;
    }
    launch();
    notify(fmt::format("Analyzing {} inputs", s.macro.inputs.size()));
}

void togglePlayback() {
    auto& s = state();
    if (busy()) return stopBusy("Stopped");
    if (!canStart(activeLayer())) return;
    s.queue = s.macro.inputs;
    beginBusy(Mode::Play);
    restart();
    if (Mod::get()->getSettingValue<bool>("intro")) showIntro(activeLayer());
}

// Despues de cada update del juego: termino la prueba?
void stepBusy(GJBaseGameLayer* layer) {
    auto& s = state();
    if (s.mode == Mode::Play) {
        if (s.dead || s.completed) stopBusy(s.dead ? "The run died" : "Replay finished");
        return;
    }
    if (s.mode != Mode::Analyze || !s.search) return;
    int end = deadline();
    bool died = s.dead && s.deathTick < end;
    if (!died && !s.completed && !s.dead && s.tick < end) return;

    if (s.phase == 6) { // does the macro survive with this offset?
        if (!died) {
            shiftMacro(s.macro.inputs, ALIGN[s.align]);
            afterAlign();
            return launch();
        }
        if (s.deathTick > s.bestTick) { s.bestTick = s.deathTick; s.bestOffset = ALIGN[s.align]; }
        if (++s.align < static_cast<int>(std::size(ALIGN))) return launch();
        // it always dies: keep the part that works
        shiftMacro(s.macro.inputs, s.bestOffset);
        int percent = s.macro.end > 0 ? s.bestTick * 100 / s.macro.end : 0;
        std::erase_if(s.macro.inputs, [&](Input const& in) { return in.time >= s.bestTick; });
        s.macro.end = s.end = s.bestTick;
        s.macro.completed = false;
        s.index = 0;
        if (s.macro.inputs.empty() || !prepare()) return stopBusy("The macro dies right at the start: wrong level or physics");
        notify(fmt::format("The macro dies about {}% of the way. Only that part is measured", percent));
        afterAlign();
        return launch();
    }
    if (s.phase == 5) { // termino la pasada de referencia
        s.phase = 0;
        return launch();
    }
    if (s.phase == 0 && fastChecking()) {
        fastVerify(died);
        return launch();
    }
    if (s.phase >= 3) {
        if (s.phase == 4) checkStep(died);
        else repairStep(!died);
        if (s.phase == -1) return finish(layer);
        return launch();
    }
    bool more = false; // queda otra prueba para este mismo click
    bool baseline = s.phase == 0 && s.search->offset == 0 && !died;
    if (s.phase == 1) {
        s.results.back().extra = !died;
        more = startRoute();
    } else if (s.search->report(!died); !s.search->done) {
        more = true;
    } else if (s.phase == 2) {
        s.counts.push_back(s.search->desync ? 0 : std::min(s.search->count(), s.search->cap));
        if (s.counts.size() < s.cands.size()) {
            makeSearch(s.follow);
            more = true;
        } else {
            auto best = std::max_element(s.counts.begin(), s.counts.end()) - s.counts.begin();
            auto& r = s.results.back();
            r.move = static_cast<double>(s.cands[best]) / s.div;
            r.gain = static_cast<double>(s.counts[best] - s.counts[0]) / s.div;
            auto [lo, hi] = std::minmax_element(s.counts.begin(), s.counts.end());
            r.chainLo = static_cast<double>(*lo) / s.div;
            r.chainHi = static_cast<double>(*hi) / s.div;
            if (Mod::get()->getSettingValue<int64_t>("note-samples") >= 2) {
                std::vector<double> values;
                for (size_t k = 1; k < s.counts.size(); ++k) values.push_back(static_cast<double>(s.counts[k]) / s.div);
                s.notes[s.macro.inputs[s.follow].time] = sampleNote(values);
            }
        }
    } else {
        auto const& in = s.macro.inputs[s.index];
        auto const& r = *s.search;
        double window = static_cast<double>(std::min(r.count(), r.cap)) / s.div;
        std::string tag = r.desync ? "desync" : r.capped ? "+" : r.split ? "*" : "";
        if (end <= static_cast<int>(in.time)) tag = "?";
        int early = 0, late = 0;
        while (r.ok.count(-(early + 1))) ++early;
        while (r.ok.count(late + 1)) ++late;
        s.results.push_back({in.time, in.button, in.p1, in.down, window, tag,
            static_cast<double>(early) / s.div, static_cast<double>(late) / s.div, in.x, in.y});
        auto& added = s.results.back();
        auto split = r.split ? splitNote(r.ok, s.div) : std::string();
        auto from = s.notes.count(added.time) ? s.notes[added.time] : std::string();
        added.note = split + (!split.empty() && !from.empty() ? "\n" : "") + from;
        for (auto const& [time, shift] : s.moved)
            if (std::abs(time - added.time) < 0.01) added.shift += shift;
        if (s.broken >= 0 && std::abs(s.broken - added.time) < 0.01) added.tag = "roto";
        for (auto const& o : s.old)
            if (o.button == added.button && o.down == added.down && o.p1 == added.p1 &&
                std::abs(o.time + added.shift - added.time) < 0.5) {
                added.delta = added.window - o.window;
                added.habit = o.habit;
                break;
            }
        if (in.down && s.results.back().valid()) {
            if (Mod::get()->getSettingValue<bool>("find-extra")) { s.phase = 1; more = true; }
            else more = startRoute();
        }
    }
    if (!more) {
        ++s.index;
        if (!prepare()) return finish(layer);
    }
    if (baseline && more && s.phase == 0) fastPromote(); // comprueba el checkpoint nuevo antes de usarlo
    launch();
}

static std::string fileKey(GJGameLevel* level) {
    int id = level->m_levelID.value();
    std::string key = std::to_string(id);
    if (id == 0) {
        key = "local-";
        for (char c : std::string(level->m_levelName)) key += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    }
    if (inEditor()) key += "-editor";
    return key;
}

static std::filesystem::path macroPath(GJGameLevel* level) {
    return saveDir() / fmt::format("macro-{}.json", fileKey(level));
}

void saveResults(GJGameLevel* level) {
    auto& s = state();
    if (s.results.empty()) return;
    auto list = matjson::Value::array();
    for (auto const& r : s.results) {
        auto o = matjson::Value::object();
        o["t"] = r.time; o["b"] = r.button; o["p1"] = r.p1; o["d"] = r.down; o["w"] = r.window;
        o["m"] = r.tag; o["e"] = r.early; o["l"] = r.late; o["x"] = r.x; o["y"] = r.y;
        o["nt"] = r.note; o["st"] = r.stale; o["sh"] = r.shift; o["dl"] = r.delta; o["cl"] = r.chainLo; o["ch"] = r.chainHi;
        o["x2"] = r.extra; o["mv"] = r.move; o["g"] = r.gain;
        o["n"] = r.habit.n; o["s"] = r.habit.sum; o["q"] = r.habit.sq;
        list.push(std::move(o));
    }
    auto root = matjson::Value::object();
    root["end"] = s.end;
    root["hash"] = std::to_string(s.savedHash);
    root["results"] = std::move(list);
    (void) utils::file::writeString(utf(saveDir() / fmt::format("analisis-{}.json", fileKey(level))),
        root.dump(matjson::NO_INDENTATION));
}

static void finish(GJBaseGameLayer* layer) {
    auto& s = state();
    if (inEditor()) s.savedHash = s.seen;
    if (s.canRepair) { // copia de la macro original para deshacer
        auto path = macroPath(layer->m_level);
        std::error_code ec;
        std::filesystem::copy_file(path, path.string() + ".orig", std::filesystem::copy_options::skip_existing, ec);
        s.last = s.macro;
        save(layer->m_level, s.last);
    }
            std::string csv = "n,frame,boton,jugador,tipo,ventana,marca\n";
            int n = 0;
            for (auto const& x : s.results) csv += fmt::format("{},{:.4f},{},{},{},{:.4f},{}\n",
                ++n, x.time, x.button, x.p1 ? 1 : 2, x.down ? "press" : "release", x.window, x.tag);
            (void) utils::file::writeString(utf(saveDir() /
                fmt::format("resultados-{}.csv", fileKey(layer->m_level))), csv);
            saveResults(layer->m_level);
            if (s.macro.imported) { s.last = s.macro; save(layer->m_level, s.last); }
    bool replay = s.autoReplay && !s.canRepair;
    s.autoReplay = false;
    stopBusy("Analysis finished");
    if (replay) Loader::get()->queueInMainThread([] { if (!busy()) togglePlayback(); });
}

// recalcula desde el primer click desactualizado (editor)
void reanalyze() {
    auto& s = state();
    auto layer = activeLayer();
    if (busy() || !layer || !inEditor()) return;
    size_t first = 0;
    while (first < s.results.size() && !s.results[first].stale) ++first;
    if (first == s.results.size()) return notify("Nothing is outdated");
    double time = s.results[first].time - 0.01;
    if (!canStart(layer)) return;
    s.old = s.results;
    s.results.resize(first);
    s.index = 0;
    while (s.index < s.macro.inputs.size() && s.macro.inputs[s.index].time < time) ++s.index;
    s.autoReplay = false;
    s.canRepair = Mod::get()->getSettingValue<std::string>("reactive") == "Repair";
    s.end = s.macro.end;
    s.started = std::chrono::steady_clock::now();
    beginBusy(Mode::Analyze);
    if (!prepare()) return stopBusy("Nothing to measure");
    s.moved.clear();
    s.broken = -1;
    s.repairs = 0;
    if (s.canRepair) s.phase = 4;
    else if (PlayLayer::get() && Mod::get()->getSettingValue<bool>("fast-start")) s.phase = 5;
    fastClear();
    launch();
}

void restoreMacro() {
    auto& s = state();
    auto layer = activeLayer();
    if (busy() || !layer) return;
    auto path = macroPath(layer->m_level);
    std::filesystem::path orig = path.string() + ".orig";
    std::error_code ec;
    if (!std::filesystem::exists(orig, ec)) return notify("There is no repair to undo");
    std::filesystem::rename(orig, path, ec);
    s.last = load(layer->m_level);
    s.cur = {};
    for (auto& r : s.results) r.stale = true;
    notify("Original macro restored");
}

void removeMacro(GJGameLevel* level) {
    std::error_code ec;
    std::filesystem::remove(macroPath(level), ec);
}

void loadResults(GJGameLevel* level) {
    auto& s = state();
    s.last = load(level); // el run guardado sigue disponible
    auto res = utils::file::readJson(utf(saveDir() / fmt::format("analisis-{}.json", fileKey(level))));
    if (!res) return;
    auto root = res.unwrap();
    s.end = static_cast<int>(root["end"].asInt().unwrapOr(0));
    s.savedHash = std::strtoull(root["hash"].asString().unwrapOr("0").c_str(), nullptr, 10);
    for (auto const& o : root["results"]) {
        Result r{o["t"].asDouble().unwrapOr(0), static_cast<int>(o["b"].asInt().unwrapOr(1)),
            o["p1"].asBool().unwrapOr(true), o["d"].asBool().unwrapOr(true),
            o["w"].asDouble().unwrapOr(0), o["m"].asString().unwrapOr("")};
        r.early = o["e"].asDouble().unwrapOr(0); r.late = o["l"].asDouble().unwrapOr(0);
        r.x = static_cast<float>(o["x"].asDouble().unwrapOr(0));
        r.y = static_cast<float>(o["y"].asDouble().unwrapOr(0));
        r.note = o["nt"].asString().unwrapOr("");
        r.stale = o["st"].asBool().unwrapOr(false);
        r.shift = o["sh"].asDouble().unwrapOr(0);
        r.delta = o["dl"].asDouble().unwrapOr(0);
        r.chainLo = o["cl"].asDouble().unwrapOr(-1);
        r.chainHi = o["ch"].asDouble().unwrapOr(-1);
        r.extra = o["x2"].asBool().unwrapOr(false);
        r.move = o["mv"].asDouble().unwrapOr(0);
        r.gain = o["g"].asDouble().unwrapOr(0);
        r.habit.n = static_cast<int>(o["n"].asInt().unwrapOr(0));
        r.habit.sum = o["s"].asDouble().unwrapOr(0);
        r.habit.sq = o["q"].asDouble().unwrapOr(0);
        s.results.push_back(r);
    }
    s.markersDirty = true;
    updatePrecision();
}

void updatePrecision() {
    auto& s = state();
    std::vector<Timing> list;
    for (auto const& r : s.results)
        if (r.valid() && r.window > 0) list.push_back({r.time / 240.0, r.window});
    auto mod = Mod::get();
    s.lstar = precision(list, {mod->getSettingValue<double>("respawn"),
        mod->getSettingValue<double>("target-hours") * 3600.0,
        mod->getSettingValue<double>("nerve"), mod->getSettingValue<double>("fatigue")});
}

// 0:[0,1) 1:[1,2) ... 5:[5,6) 6:[6,8) 7:[8,10) 8:[10,12]
int tierOf(double w) {
    return w < 6 ? std::max(0, static_cast<int>(w)) : w < 8 ? 6 : w < 10 ? 7 : 8;
}

char const* tierShort(int tier) {
    static char const* const names[] = {"0-1", "1-2", "2-3", "3-4", "4-5", "5-6", "6-8", "8-10", "10+"};
    return names[tier];
}

cocos2d::ccColor3B tierColor(int tier) {
    static const cocos2d::ccColor3B colors[] = {{255,95,135}, {255,95,80}, {255,180,85}, {255,245,140},
        {130,235,140}, {130,245,250}, {115,185,250}, {120,125,250}, {185,130,250}};
    return colors[tier];
}

void save(GJGameLevel* level, Run const& run) {
    if (run.inputs.empty()) return;
    auto root = matjson::Value::object();
    auto list = matjson::Value::array();
    for (auto const& in : run.inputs) {
        auto o = matjson::Value::object();
        o["t"] = in.time; o["b"] = in.button; o["p1"] = in.p1; o["d"] = in.down;
        o["x"] = in.x; o["y"] = in.y; o["h"] = in.hold;
        list.push(std::move(o));
    }
    root["end"] = run.end;
    root["completed"] = run.completed;
    root["imported"] = run.imported;
    root["inputs"] = std::move(list);
    (void) utils::file::writeString(utf(macroPath(level)), root.dump(matjson::NO_INDENTATION));
}

Run load(GJGameLevel* level) {
    Run run;
    auto res = utils::file::readJson(utf(macroPath(level)));
    if (!res) return run;
    auto root = res.unwrap();
    run.end = static_cast<int>(root["end"].asInt().unwrapOr(0));
    run.completed = root["completed"].asBool().unwrapOr(false);
    run.imported = root["imported"].asBool().unwrapOr(false);
    for (auto const& o : root["inputs"]) {
        run.inputs.push_back({
            o["t"].asDouble().unwrapOr(0),
            static_cast<int>(o["b"].asInt().unwrapOr(1)),
            o["p1"].asBool().unwrapOr(true),
            o["d"].asBool().unwrapOr(false),
            static_cast<float>(o["x"].asDouble().unwrapOr(0)),
            static_cast<float>(o["y"].asDouble().unwrapOr(0)),
            o["h"].asBool().unwrapOr(true)});
    }
    return run;
}

std::string overlayText() {
    auto& s = state();
    if (s.mode == Mode::Analyze && s.phase == 6) return "Matching the macro to the level...";
    if (s.mode == Mode::Analyze && s.phase == 5) return "Reference pass...";
    if (s.mode == Mode::Analyze && s.phase >= 3) return "Fixing clicks...";
    if (s.mode == Mode::Analyze && s.search) {
        double done = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.started).count();
        double left = s.index ? done / s.index * (s.macro.inputs.size() - s.index) : 0;
        return fmt::format("Analyzing {}/{} ({}%)\ntrying {:+}\n~{:.0f}s left", s.index + 1,
            s.macro.inputs.size(), s.index * 100 / s.macro.inputs.size(),
            static_cast<double>(s.search->offset) / s.div, left);
    }
    std::string text = s.feedback;
    for (auto const& r : s.results)
        if (r.stale) { text += "\nOutdated clicks (~)"; break; }
    return text;
}

} // namespace afw
