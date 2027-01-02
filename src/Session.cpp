#include "Learning.hpp"
#include "History.hpp"
#include "Session.hpp"
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <algorithm>
#include <string_view>

using namespace geode::prelude;

namespace afw {

State& state() { static State s; return nerfSandbox?*nerfSandbox:s; }

static int subDivision() {
    auto sub = Mod::get()->getSettingValue<std::string>("subframe");
    return sub == "1/2" ? 2 : sub == "1/4" ? 4 : sub == "1/8" ? 8 : sub == "1/16" ? 16 : 1;
}

static bool needReference() {
    return !inEditor() || Mod::get()->getSettingValue<bool>("find-extra") || Mod::get()->getSettingValue<bool>("checkpoints") || Mod::get()->getSettingValue<bool>("rejoin");
}

static std::filesystem::path macroPath(GJGameLevel* level);

static std::string fileKey(GJGameLevel* level);

static void notify(std::string const& text) {
    Notification::create(text, NotificationIcon::Info)->show();
}

void startAttempt() {
    auto& s = state();
    s.heard=-1;
    s.deathPercent=-1; s.finishTick=-1;
    s.restoredAt=-1; s.restoredInputs=0; s.fullStep=0;
    s.tick = 0; s.from = 0; s.accum = 0; s.next = 0;
    if (s.mode != Mode::Analyze) for (auto& r : s.results) r.hit = false;
    s.dead = s.completed = s.converged = false;
    for (auto& player : s.held) for (auto& key : player) key = false;
    // un intento desde un start position no sirve como run
    s.partial = !busy() && PlayLayer::get() && PlayLayer::get()->m_startPosObject; s.deathTick = -1;
    s.pending[0].clear(); s.pending[1].clear();
    if (s.mode == Mode::Record) { s.cur = {}; }
    s.out = false;
}

void closeAttempt(bool completed) {
    auto& s = state();
    if (s.mode != Mode::Record || s.partial || s.last.imported || s.cur.inputs.empty()) return;
    s.cur.end = s.tick;
    s.cur.completed = completed;
    if (inEditor() && !s.last.inputs.empty()) { s.cur = {}; return; }
    if (s.last.inputs.empty() || (!inEditor() && s.cur.end >= s.last.end)) s.last = s.cur;
    s.cur = {};
    if (inEditor()) s.fresh = true;
}

// Al morir o completar: compara tus clicks con los medidos (una sola pasada, no corre mientras jugas)
void deathReport(bool died,skill::Impact impact) {
    auto& s = state();
    s.feedback.clear();
    if(busy()) return;
    bool show=died && Mod::get()->getSettingValue<bool>("death-report");
    if(show) {
        s.feedbackAt=std::chrono::steady_clock::now();
        s.feedback=s.tick<=0?"Died: death tick unavailable":"Died: no recent measured window";
    }
    if(s.tick<=0 || s.mapsOutdated || s.results.empty() || s.temporary ||
       (s.partial && PlayLayer::get() && PlayLayer::get()->m_startPosObject)) return;
    int const now = s.tick;
    auto pl=PlayLayer::get();
    const bool real=pl && !pl->m_isPracticeMode && !s.partial && !s.cur.stitched &&
        !s.restoredInputs && !s.mapsOutdated && !busy() && s.from==0 && now>0;
    static std::uint64_t serial=0;
    auto attempt=serial=std::max(serial+1,static_cast<std::uint64_t>(
        std::chrono::system_clock::now().time_since_epoch().count()));
    if(real) for(auto const& r:s.results) {
        auto const& v=r.personal.samples;
        if(!v.empty() && v.back().attempt>=attempt && v.back().attempt!=UINT64_MAX)
            serial=attempt=v.back().attempt+1;
    }
    std::vector<bool> used(s.results.size(), false);
    double worst = -1;      // momento del fallo mas reciente
    std::string text;
    double unmatched=-1;
    for (auto const& in : s.cur.inputs) {
        if(in.time<s.from || in.practiceSeam)continue;
        auto it = std::lower_bound(s.results.begin(), s.results.end(), in.time - 24,
            [](Result const& r, double t) { return r.time < t; });
        size_t best = s.results.size();
        for (size_t k = it - s.results.begin(); k < s.results.size() && s.results[k].time <= in.time + 24; ++k) {
            auto const& r = s.results[k];
            if (used[k] || r.stale || !r.valid() || (real && r.mode!=in.mode) || r.time<s.from || r.button != in.button || r.p1 != in.p1 || r.down != in.down) continue;
            if (best == s.results.size() || std::abs(r.time - in.time) < std::abs(s.results[best].time - in.time)) best = k;
        }
        bool recent = in.time<=now+1 && now-in.time<=150;
        if (best == s.results.size()) {
            if(recent && (in.down || in.fly)) unmatched=std::max(unmatched,in.time);
            continue;
        }
        auto& r = s.results[best];
        used[best] = true;
        double d = in.time - r.time;
        if(real && r.mode==in.mode) {
            r.habit.add(d);
            r.personal.observe({attempt,d,false});
        }
        if(show && recent && in.time>worst && in.mode==r.mode) {
            worst=in.time;
            auto const& mask=r.personal.main;
            auto edge=in.down?"press":"release";
            if(mask.ok.empty() && (r.early<0 || r.late<0 ||
               (r.early==0 && r.late==0 && (r.window!=1 || r.fine)))) {
                text="Died: measured bounds unavailable";
                continue;
            }
            double off=mask.distance(d,r.early,r.late);
            if(std::abs(off)<1.e-6) text=fmt::format("Died: {} in window (0 ticks off)",edge);
            else text=fmt::format("Died: {} {:.2f} ticks {}",edge,std::abs(off),off>0?"late":"early");
        }
    }
    for (size_t k = 0; k < s.results.size(); ++k) {
        auto& r = s.results[k];
        auto const& mask=r.personal.main;
        double end=r.time+(mask.ok.empty() || mask.div<=0?r.late:double(mask.ok.back())/mask.div);
        if(real && !used[k] && !r.stale && r.valid() && !r.extra && end<now && r.time>=s.from)
            r.personal.observe({attempt,0,true});
        if (!show || used[k] || r.stale || !r.valid() || !r.down || r.extra ||
            r.time<s.from || end>=now || now-end>150 ||
            (mask.ok.empty() && !r.early && !r.late && (r.window!=1 || r.fine))) continue;
        if (end > worst) {
            worst = end;
            text=fmt::format("Died: missed press, closed {:.2f} ticks ago",now-end);
        }
    }
    if(real) {
        // Keep one terminal observation. This is not a causal label on the input.
        if(died)for(auto it=s.results.rbegin();it!=s.results.rend();++it) {
            if(!it->valid() || it->stale || (it->extra && !it->routeChanged && !it->holdChanged))continue;
            auto& samples=it->personal.samples;
            if(samples.empty() || samples.back().attempt!=attempt)continue;
            samples.back().death=now;
            break;
        }
        impact.attempt=attempt;impact.died=died;impact.tick=now;
        logAttempt(impact);
    }
    if(!show) return;
    if(unmatched>=0 && unmatched>=worst) s.feedback="Died: no matching recent input";
    else if(!text.empty()) s.feedback=text;
}

static int modeOf(PlayerObject* p) {
    return p->m_isShip ? 1 : p->m_isBall ? 2 : p->m_isBird ? 3 : p->m_isDart ? 4
         : p->m_isRobot ? 5 : p->m_isSpider ? 6 : p->m_isSwing ? 7 : 0;
}

static void capturePartner(Input& input,GJBaseGameLayer* layer) {
    auto other=input.p1?layer->m_player2:layer->m_player1;
    input.sharedDual=layer->m_gameState.m_isDualMode && other && layer->m_level && !layer->m_level->m_twoPlayerMode;
    input.x2=input.sharedDual?other->getPositionX():0.f;
    input.y2=input.sharedDual?other->getPositionY():0.f;
}

void record(GJBaseGameLayer* layer, bool down, int button, bool p1) {
    auto& s = state();
    if (s.mode != Mode::Record || s.dead || s.cur.inputs.size() >= 20000) return;
    if (s.resetting || s.checkpointIO || s.tick == 0) return;
    if (button < 1 || button > 3 || (button != 1 && !layer->m_isPlatformer)) return;
    bool& held = s.held[p1 ? 0 : 1][button];
    if (held == down) return;
    held = down;
    int tick = s.tick;
    double frac = s.fullStep > 0 ? s.accum / s.fullStep : 0;
    if (frac > 0.999) { ++tick; frac = 0; }
    Input in{tick + frac, button, p1, down};
    if (auto pl = p1 ? layer->m_player1 : layer->m_player2) {
        in.x = pl->getPositionX(); in.y = pl->getPositionY();
        in.hold = pl->m_isShip || pl->m_isDart || pl->m_isRobot || pl->m_isSwing;
        in.fly = pl->m_isShip || pl->m_isDart || pl->m_isSwing;
        in.mode = modeOf(pl);
        capturePartner(in,layer);
    }
    if(s.cur.stitched) plan::markSeam(s.cur.inputs,in,s.restoredAt,s.restoredInputs);
    s.cur.inputs.push_back(in);
}

static void send(GJBaseGameLayer* layer, Input const& in) {
    auto& s = state();
    if (s.mode == Mode::Analyze && (s.phase == 5 || s.alignReference || (s.phase == 0 && s.search && s.search->offset == 0))) {
        auto& inputs = s.macro.inputs;
        auto it = std::lower_bound(inputs.begin(), inputs.end(), in.time,
            [](Input const& item, double time) { return item.time < time; });
        for (; it != inputs.end() && it->time == in.time; ++it) {
            auto& m = *it;
            if (m.time != in.time || m.button != in.button || m.p1 != in.p1 || m.down != in.down) continue;
            if (auto pl = in.p1 ? layer->m_player1 : layer->m_player2) {
                m.x = pl->getPositionX(); m.y = pl->getPositionY();
                m.hold = pl->m_isShip || pl->m_isDart || pl->m_isRobot || pl->m_isSwing;
                m.fly = pl->m_isShip || pl->m_isDart || pl->m_isSwing;
                m.mode = modeOf(pl);
                capturePartner(m,layer);
            }
            break;
        }
    }
    // Capture before dispatch. A teleport or dash can move the player
    // between this sub-tick and the end of the rendered frame.
    if(nerfSandbox && s.nerfFocus && in.down) {
        auto const& key=*s.nerfFocus;
        if(key.time==in.time && key.p1==in.p1 && key.button==in.button) {
            auto p=in.p1?layer->m_player1:layer->m_player2;
            s.nerfMatched=p && std::abs(p->getPositionX()-key.x)<=25.f &&
                std::abs(p->getPositionY()-key.y)<=45.f;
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
        auto& in = s.queue[s.next++];
        if(s.mode==Mode::Analyze && s.phase==routePhase && (in.p1?layer->m_player1:layer->m_player2)) {
            auto p=in.p1?layer->m_player1:layer->m_player2;
            in.mode=modeOf(p);
            in.hold=p->m_isShip || p->m_isDart || p->m_isRobot || p->m_isSwing;
            in.fly=p->m_isShip || p->m_isDart || p->m_isSwing;
            in.x=p->getPositionX(); in.y=p->getPositionY();
            capturePartner(in,layer);
        }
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
    if (mode == Mode::Analyze) {
        s.cache = {};
        s.measured.clear();
        s.referenceThrough=-1;
        s.alignReference=false;
        s.timingSettings=false;
        s.probes.clear();
        s.probeAt = 0;
        auto audio = FMODAudioEngine::sharedEngine();
        s.musicVolume = audio->getBackgroundMusicVolume();
        s.sfxVolume = audio->getEffectsVolume();
        audio->setBackgroundMusicVolume(0.f);
        audio->setEffectsVolume(0.f);
        s.muted = true;
    }
    s.mode = mode;
    if (inEditor()) {
        s.startPos = LevelEditorLayer::get()->m_startPosObject;
        LevelEditorLayer::get()->m_startPosObject = nullptr;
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
        s.startPos = pl->m_startPosObject;
        pl->m_startPosObject = nullptr;
    }
}

void stopBusy(char const* msg) {
    auto& s = state();
    if (!busy()) return;
    if(s.mode==Mode::Analyze && s.phase==routePhase &&
       (!msg || std::string_view(msg)=="Cancelled" || std::string_view(msg)=="Stopped")) {
        geode::log::info("Pathfinder cancelled at tick {}. {}",s.tick,routeStatus());
        msg="Pathfinder cancelled. Nothing saved.";
    }
    if(s.soloPlayback) {
        s.swapMap(s.solo);
        s.soloPlayback=false;
    }
    if(s.mapOnly) {
        projClear();
        s.swapMap(s.parked);
        s.mapOnly=s.full=false;
        s.end=s.priorEnd;s.temporary=s.priorTemporary;
        s.cutRun=s.previousCut;s.cutPercent=s.previousPercent;
        s.phase=0;
    }
    if (!s.targets.empty()) { s.results = s.old; s.targets.clear(); } // recalculo cancelado
    if (s.mode == Mode::Analyze && s.full && s.phase != 6) // quedo a medias: se puede continuar
        if (auto layer = activeLayer()) saveResume(layer->m_level);
    s.cache = {};
    s.libraryRun=s.alignReference=false;
    s.profile.clear();
    s.full = false;
    if (s.quick) {s.end=s.macro.end; s.markersDirty=true;}
    s.quick = false;
    if (s.restore) {
        s.results = s.backup; s.restore = false; s.temporary = false;
        projClear(); // el camino seguro anterior tambien vuelve
        s.cutRun=s.previousCut;s.cutPercent=s.previousPercent;
        if (auto layer = activeLayer(); layer && s.previousMap) {
            s.mapsOutdated=false;
            projLoad(layer->m_level,s.previousMap);
            if(s.gapGeneration!=s.previousMap) projClear();
        }
    }
    finishVideo();
    fastClear();
    if (s.muted) {
        auto audio = FMODAudioEngine::sharedEngine();
        audio->stopAllEffects();
        audio->setBackgroundMusicVolume(s.musicVolume);
        audio->setEffectsVolume(s.sfxVolume);
        s.muted = false;
    }
    s.projection = s.framegaps = false;
    if (auto layer = activeLayer()) {
        projRemove(layer);
        clearReplayHUD(layer);
    }
    s.idle = false;
    s.search.reset();
    s.queue.clear();
    if (auto pl = PlayLayer::get()) {
        pl->m_level->m_attempts = s.attempts;
        pl->m_level->m_jumps = s.jumps;
        pl->m_level->m_clicks = s.clicks;
        pl->m_startPosObject = s.startPos;
        // Keep the last synthetic reset in test mode too.
        restart();
        pl->m_isTestMode = s.oldTest;
    } else {
        s.resetting = true;
        stopPlaytest();
        s.resetting = false;
        if (auto editor = LevelEditorLayer::get()) {
            editor->m_startPosObject = s.startPos;
            editor->m_objectLayer->setPosition(s.camera);
            editor->m_objectLayer->setScale(s.zoom);
        }
    }
    if (s.hidden) {
        if (auto layer = activeLayer()) layer->m_objectLayer->setVisible(true);
        s.hidden = false;
    }
    s.introLeft = 0;
    bool const wasPlay = s.mode == Mode::Play;
    if(s.phase==routePhase) {
        clearRoute();
        clearRoutePreview();
        s.phase=0;
    }
    if (s.phase == 9) {
        s.optimization = {};
        s.optimized = {};
        s.phase = 0;
    }
    s.mode = Mode::Record;
    if(inEditor() && s.showInEditor) {
        s.objects=snapshot(activeLayer());
        s.seen=levelHash(s.objects);
        s.tracking=true;
    }
    if(wasPlay)s.restoreArchive();
    startAttempt();
    if (wasPlay && msg && PlayLayer::get()) playSong(); // el replay la habia tomado
    s.markersDirty = true;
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
    auto releaseMode = Mod::get()->getSettingValue<std::string>("release-mode");
    auto skip = [&](Input const& i) {
        if (i.practiceSeam) return true;
        if (s.targets.empty() && !i.down && (releaseMode == "Off" || (releaseMode == "Ship, wave, robot, swing" && !i.hold))) return true;
        return !s.targets.empty() && std::none_of(s.targets.begin(), s.targets.end(),
            [&](Input const& t) { return t.p1==i.p1 && t.button==i.button && t.down==i.down &&
                std::abs(t.time-i.time)<1.e-6; });
    };
    if (s.measured.empty()) {
        for (size_t i = 0; i < in.size(); ++i)
            if (!skip(in[i])) s.measured.push_back(i);
        s.pressPrefix.assign(1,0);
        for(auto i:s.measured) s.pressPrefix.push_back(s.pressPrefix.back()+in[i].down);
    }
    while(s.index<in.size()) {
        auto const& e=in[s.index];
        if(skip(e)) {++s.index;continue;}
        if(!e.down) {
            auto press=opt::neighbor(in,s.index,-1);
            if(press<in.size() && in[press].down) {
                auto it=std::find_if(s.results.rbegin(),s.results.rend(),[&](auto const& r){
                    return r.p1==e.p1 && r.button==e.button && r.down;
                });
                if(it!=s.results.rend() && it->time==in[press].time && it->tag=="skip") {
                    ++s.index;
                    continue;
                }
            }
        }
        break;
    }
    if (s.index >= in.size()) return false;

    s.phase = 0;
    s.div = 1;
    s.adapt = 0;
    makeSearch(s.index);
    return true;
}

static void makeSearch(size_t index) {
    auto& s = state();
    auto const& in = s.macro.inputs;
    auto const& me = in[index];
    double prev = 0, after = s.macro.end;
    auto before = opt::neighbor(in,index,-1);
    if (before < in.size()) prev = in[before].time;
    auto next = me.down ? find(index,true) : opt::neighbor(in,index,1);
    if (next < in.size()) after = in[next].time;
    auto precision = s.profile.empty()?Mod::get()->getSettingValue<std::string>("precision"):s.profile;
    auto mode = precision == "Deep" ? Precision::Deep
              : precision == "Fast" ? Precision::Fast
              : precision == "Max" ? Precision::Max : Precision::Normal;
    if(s.phase==2 && before<in.size() && !in[before].down) {
        // A moved first press can free the next button earlier or keep
        // it held longer. Search from the actual release of this branch.
        double delta=double(s.cands[s.counts.size()])/s.div;
        double press=in[s.index].time+delta;
        if(delta!=0 && !in[before].hold)
            prev=std::min(std::max(0.,prev+delta),std::max(press,me.time-.0625));
        else if(delta!=0 && prev<=press) prev=press+(prev-in[s.index].time);
    }
    int cap = measureLimit() * s.div;
    // Strict ordering for fractional macro times, including off-grid neighbours.
    int lo = std::max(-cap, static_cast<int>(std::floor((prev-me.time)*s.div+1.e-8))+1);
    int hi = std::min(cap, static_cast<int>(std::ceil((after-me.time)*s.div-1.e-8))-1);
    s.cache.failed.death=-1;
    s.search.emplace(std::min(lo, 0), std::max(hi, 0), cap, mode);
    if (s.phase == 2) {
        // Shifting the first click can invalidate the centre of the next
        // window even though a shifted second click still survives.
        s.search->allowOffCenter=mode==Precision::Deep && s.cands[s.counts.size()]!=0;
        return;
    }
    auto begin=std::lower_bound(s.prior.begin(),s.prior.end(),me.time-1.e-6,
        [](Result const& r,double t){return r.time<t;});
    for(auto it=begin;it!=s.prior.end() && it->time<=me.time+1.e-6;++it) {
        auto const& r=*it;
        if (!r.stale && r.valid() && r.button == me.button && r.p1 == me.p1 && r.down == me.down &&
            std::abs(r.time - me.time) < 1.e-6) {
            s.search->seed[0] = static_cast<int>(std::lround(r.early * s.div));
            s.search->seed[1] = static_cast<int>(std::lround(r.late * s.div));
            break;
        }
    }
}

static constexpr int ADAPT[] = {0, -1, 1};

static int deadline() {
    auto& s = state();
    int last = s.macro.completed ? s.macro.end : s.macro.end - 1;
    if(s.full && !s.cutRun && (s.phase==5 || s.phase==6 || (s.phase==4 && s.fixing))) {
        // An imported duration may be just the last command plus one second.
        // Wait for the native finish, with a bounded tail for stalled levels.
        return s.macro.completed ? std::min(s.macro.end,100000000)+14400 : s.macro.end;
    }
    if (s.phase == 4 && s.quick) return std::min(s.end, last);
    if (s.phase >= 4 && s.phase != 8 && s.phase != 10) return last;
    if (s.phase == 3) return std::min(s.goal, last);
    auto const& in = s.macro.inputs;
    if(!s.timingSettings) {
        auto mod=Mod::get();
        s.untilNext=mod->getSettingValue<bool>("until-next");
        s.surviveFrames=static_cast<int>(mod->getSettingValue<int64_t>("survive-frames"));
        s.marginFrames=static_cast<int>(mod->getSettingValue<int64_t>("margin-frames"));
        s.timingSettings=true;
    }
    int extra=s.surviveFrames;
    size_t i = s.phase == 2 ? s.follow : s.index;
    double from = in[i].time;
    if (s.phase == 1 || s.phase == 8 || s.phase == 10) {
        size_t n = find(s.index, true);
        from = n < in.size() ? in[n].time : s.macro.end;
    } else if (s.untilNext) {
        bool deep=s.search && s.search->mode==Precision::Deep;
        size_t n = find(i,true);
        if (n < in.size()) {
            from = in[n].time;
            extra = !deep && in[i].fly ? 1 : s.marginFrames;
        }
    }
    int target = static_cast<int>(from) + extra;
    if (s.phase == 0 && s.adapt && s.search) { // el siguiente click se movio: esperar a que ocurra
        double moved = in[s.index].fly ? (s.adapt > 1 ? static_cast<double>(s.search->offset) / s.div : 0)
                                       : static_cast<double>(ADAPT[s.adapt]);
        target += static_cast<int>(std::ceil(std::max(0.0, moved)));
    }
    if(s.search && (s.phase==0 || s.phase==2)) {
        // Even a short custom survival rule must execute the tested edge.
        double at=in[i].time+double(s.search->offset)/s.div;
        target=std::max(target,int(std::floor(at))+1);
    }
    // no se puede exigir mas de lo que llego el run original
    return std::min(target, last);
}

static constexpr int ALIGN[] = {0, -1, 1, -2, 2};

static void shiftMacro(std::vector<Input>& list, double frames) {
    for (auto& in : list) in.time = std::max(0.0, in.time + frames);
}

// state after the offset search: reference pass (fast start) or straight to measuring
static void afterAlign() {
    auto& s = state();
    s.phase = needReference() ? 5 : 0;
}

static void launch() {
    auto& s = state();
    if(s.phase==5 || s.phase==6)learningReset();
    ++s.trials;
    s.invalidTiming=false;
    s.gapTail={};
    if (s.phase == 0 && !fastChecking() && s.probeAt < s.probes.size() &&
        (s.index >= s.macro.inputs.size() || s.probes[s.probeAt].press <= s.macro.inputs[s.index].time))
        s.phase = 7;
    if(s.full && (s.phase==0 || s.phase==1 || s.phase==2 || s.phase==8 || s.phase==10))
        ++s.eta.edgeTrials;
    bool timing = (s.phase == 0 || s.phase == 2) && !fastChecking();
    // Omitting edges preserves stable order. Copy each retained command
    // once, without erasing and shifting the remaining macro twice.
    auto omit=[&](size_t first,size_t second) {
        auto const& in=s.macro.inputs;
        s.cache.reusable=s.cache.hit=s.cache.eligible=false;
        s.cache.insertedCount=0;
        s.queue.clear();
        s.queue.reserve(in.size());
        auto append=[&](size_t a,size_t b){
            s.queue.insert(s.queue.end(),in.begin()+a,in.begin()+b);
        };
        append(0,first);
        append(first+1,second);
        if(second<in.size()) append(second+1,in.size());
    };
    if(s.phase==1) {
        s.buffer={};
        auto release=find(s.index,false);
        if(release>=find(s.index,true)) release=s.macro.inputs.size();
        omit(s.index,release);
        s.trialEnd=deadline();
        s.settle=s.macro.inputs[release<s.macro.inputs.size()?release:s.index].time;
        return fastRestart();
    }
    s.centeredRoute = s.phase == 2 && s.cands[s.counts.size()] == 0;
    if (s.phase == 7) {
        if(!s.retryRoute) s.mapAt=std::chrono::steady_clock::now();
        auto const& probe=s.probes[s.probeAt];
        // Keep original ties first. Copy each unmodified range just once
        // even for a pair of taps, without shifting the entire suffix.
        s.cache.reusable=s.cache.hit=s.cache.eligible=false;
        auto const& original=s.macro.inputs;
        if(probe.omit) {
            omit(probe.omit-1,probe.other-1);
            s.trialEnd=probe.until;
            s.settle=probe.release;
            return fastRestart();
        }
        std::array<Input,4> inserts{{
            {double(probe.press),1,probe.p1,!probe.interrupt},
            {double(probe.release),1,probe.p1,probe.interrupt},
            {double(probe.again),1,probe.p1,true},
            {double(probe.again+4),1,probe.p1,false}
        }};
        s.cache.probe(original,s.queue,inserts,probe.again?4:2);
        s.trialEnd = probe.until;
        s.settle = probe.again ? probe.again+4 : probe.release;
        return fastRestart();
    }
    s.cache.begin(s.macro.inputs,s.queue,timing || (s.phase==0 && fastChecking()));
    s.trialEnd = deadline();
    if (s.phase == 6) shiftMacro(s.queue, ALIGN[s.align]);
    auto shift = [&](size_t i, int units) {
        s.cache.touch(i);
        auto& t = s.queue[i].time;
        t = std::max(0.0, t + static_cast<double>(units) / s.div);
    };
    // al mover un press: en cubo/bola/ufo/spider el release va con el; en ship/wave solo si lo pasaria
    auto movePress = [&](size_t i, int units) {
        if (!units) return;
        size_t release = s.macro.inputs[i].down ? find(i, false) : s.queue.size();
        shift(i, units);
        if (release >= s.queue.size()) return;
        s.cache.touch(release);
        double hold = s.macro.inputs[release].time - s.macro.inputs[i].time;
        if (!s.macro.inputs[release].hold) {
            shift(release, units);
            size_t next = find(i, true); // el release nunca cruza el proximo press
            if (next < s.queue.size())
                s.queue[release].time = std::min(s.queue[release].time,
                    std::max(s.queue[i].time, s.macro.inputs[next].time - 0.0625));
        }
        else if (s.queue[release].time <= s.queue[i].time) s.queue[release].time = s.queue[i].time + hold;
    };
    if (s.phase == 0 && !fastChecking()) {
        movePress(s.index, s.search->offset);
        size_t next = find(s.index, true);
        if (s.adapt && s.macro.inputs[s.index].fly) { // mismo tiempo apretado; en el 2do intento tambien el siguiente
            size_t release = find(s.index, false);
            if (s.macro.inputs[s.index].down && release < s.queue.size())
                s.queue[release].time = std::max(s.queue[s.index].time, s.macro.inputs[release].time + static_cast<double>(s.search->offset) / s.div);
            if (s.adapt > 1 && next < s.queue.size()) movePress(next, s.search->offset);
        } else if (s.adapt && next < s.queue.size()) movePress(next, ADAPT[s.adapt] * s.div);
    }
    if (s.phase == 2) {
        movePress(s.index, s.cands[s.counts.size()]);
        movePress(s.follow, s.search->offset);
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
    if (s.phase == 10) {
        if (s.shortened < s.queue.size()) s.queue[s.shortened].time = s.tapEnd;
        else {
            auto up=s.queue[s.index];
            up.down=false;
            up.time=s.tapEnd;
            s.queue.push_back(up);
        }
    }
    if (s.phase == 8) {
        if (s.buffer.joining) {
            s.queue.erase(s.queue.begin() + s.index);
            s.queue.erase(s.queue.begin() + s.buffer.previous);
        } else {
            s.queue[s.index].time = s.buffer.start;
        }
    }
    double base = s.index < s.macro.inputs.size() ? s.macro.inputs[s.index].time : 0;
    if (timing) {
        if(s.phase==2) base = s.macro.inputs[s.follow].time;
        bool repeating=s.phase==2 && s.repeatStart!=0;
        // Retries can generate exactly the same queue (notably a flight
        // hold that was already shifted). Reuse only identical edits,
        // deadlines and settle times. Never cache repeated-note samples.
        bool allow = !repeating && s.search->offset != 0;
        if(s.cache.lo<s.cache.hi) {
            // Sorting a crossed release past the next press would turn
            // two jumps into one. Check changed edges before sorting.
            for(auto j=s.cache.lo;j<s.cache.hi;++j) {
                double at=s.queue[j].time;
                if(at==s.macro.inputs[j].time) continue;
                auto left=opt::neighbor(s.queue,j,-1);
                auto right=opt::neighbor(s.queue,j,1);
                if(at<1.e-8 || (left<s.queue.size() && s.queue[left].time>=at) ||
                   (right<s.queue.size() && s.queue[right].time<=at)) {
                    s.invalidTiming=true;
                    s.cache.hit=true; // consume without simulating or mapping
                    return;
                }
            }
        }
        s.settle = s.cache.finish(s.macro.inputs,s.queue,base,s.trialEnd,allow);
        // Off-center probes supply no map samples. Never let one replace a map trial.
        s.cache.key.offCenter=s.phase==2 && !s.centeredRoute;
        // Unedited note anchors already ran as part of the reference.
        // Keep ordinary offset-zero trials to collect and verify checkpoints.
        if (!repeating && ((s.phase==2 && s.centeredRoute) || (s.phase==0 && s.div>1)) && !s.search->offset &&
            s.cache.key.edits[0].first==0 && s.trialEnd<=s.referenceThrough) {
            s.tick=s.trialEnd;
            s.dead=s.completed=s.converged=false;
            s.deathTick=-1;
            s.cache.hit=true;
            return;
        }
        trial::Outcome known{};
        if (s.cache.lookup(known) || s.cache.priorDeath(s.macro.inputs,known)) {
            s.tick=known.tick;
            s.dead=known.death>=0;
            s.deathTick=known.death;
            s.completed=false;
            s.converged=known.converged;
            return;
        }
        return fastRestart();
    }
    s.settle = plan::lastChange(s.macro.inputs, s.queue, base);
    auto earlier = [](Input const& a, Input const& b) { return a.time < b.time; };
    if (!std::is_sorted(s.queue.begin(), s.queue.end(), earlier))
        std::stable_sort(s.queue.begin(), s.queue.end(), earlier);
    fastRestart();
}

// arranca la busqueda de ruta si tiene sentido
// se queda con la parte de la macro que funciona
static bool truncateAt(int tick) {
    auto& s = state();
    if(tick>=s.macro.end && s.cutRun) return false;
    s.cutRun=true;
    s.cutPercent=s.bestPercent;
    auto where=s.cutPercent>=0 ? fmt::format("{:.2f}%",s.cutPercent) : fmt::format("tick {}",tick);
    s.analysisNotice=fmt::format("Macro died at {} - analyzing only to {}",where,where);
    notify(s.analysisNotice);
    std::erase_if(s.macro.inputs, [&](Input const& in) { return in.time >= tick; });
    s.cache={};
    s.measured.clear();
    s.macro.end = s.end = tick;
    s.macro.completed = false;
    s.fixing = false;
    s.index = 0;
    if (s.macro.inputs.empty() || (!s.mapOnly && !prepare())) return false;
    s.referenceThrough=-1;
    s.refPos.clear();s.refHalf.clear();s.refLift.clear();
    fastClear();
    afterAlign();
    return true;
}

static void startRepair() {
    auto& s = state();
    s.fixes.clear();
    int range = static_cast<int>(Mod::get()->getSettingValue<int64_t>("repair-frames"));
    std::vector<double> steps;
    if (s.fixing) steps = {-1, 1, -0.5, 0.5, -2, 2, -0.25, 0.25, -3, 3}; // desincronizacion: ajustes finos
    else for (int k = 1; k <= range; ++k) { steps.push_back(k); steps.push_back(-k); }
    for (double o : steps) {
            s.fixes.push_back({o, o, 0});   // mover el click entero
            s.fixes.push_back({0, o, 0});   // hold mas largo o corto
            s.fixes.push_back({o, 0, 0});
        }
    if (!s.fixing) { // micro-click o sacarlo: solo al reparar tras editar, nunca para una macro
        s.fixes.push_back({0, 0, 2});
        s.fixes.push_back({0, 0, 1});
    }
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
        if (s.other != SIZE_MAX) { // probar con el otro click
            s.culprit = s.other;
            s.other = SIZE_MAX;
            s.fix = 0;
            return;
        }
        s.broken = in[s.culprit].time; // sin solucion
        if (s.fixing) {
            if (!truncateAt(s.goal - 12)) s.phase = -1;
            return;
        }
    } else if (f.kind == 1) {
        if (release < in.size()) in.erase(in.begin() + release);
        in.erase(in.begin() + s.culprit);
    } else {
        in[s.culprit].time += f.press;
        if (release < in.size()) in[release].time = f.kind == 2 ? in[s.culprit].time + 1 : in[release].time + f.release;
        s.moved.push_back({in[s.culprit].time, f.press});
        if (!s.targets.empty()) { // el click movido tambien se vuelve a medir
            double now = in[s.culprit].time;
            s.targets.push_back(in[s.culprit]);
            std::erase_if(s.results, [&](Result const& r) { return std::abs(r.time - (now - f.press)) < 0.01; });
            s.index = 0;
        }
    }
    s.phase = survived && ++s.repairs < (s.fixing ? 200 : 20) ? 4 : 0;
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
        size_t next = in.size();
        for (size_t i = 0; i < in.size() && next == in.size(); ++i)
            if (in[i].down && in[i].time > s.deathTick) next = i;
        s.other = SIZE_MAX;
        if (next < in.size() && in[next].time - s.deathTick < 40) { // llegaba tarde
            if (found < in.size()) s.other = found;
            found = next;
        } else if (next < in.size() && in[next].time - s.deathTick < 120) s.other = next;
        if (found < in.size()) {
            s.culprit = found;
            s.goal = s.deathTick + (s.fixing ? 12 : static_cast<int>(Mod::get()->getSettingValue<int64_t>("survive-frames")));
            startRepair();
            return;
        }
    }
    if (s.fixing) {
        if (died) { if (!truncateAt(s.deathTick)) s.phase = -1; return; }
        s.fixing = false;
        s.index = 0;
        notify(fmt::format("Macro fixed: {} clicks moved", s.moved.size()));
    }
    s.phase = 0;
    if (!prepare()) s.phase = -1;
    else if (!s.quick && needReference()) { fastClear(); s.phase = 5; }
}

static void finish(GJBaseGameLayer* layer);

static bool startRoute() {
    auto& s = state();
    auto const& r = s.results.back();
    bool notes = Mod::get()->getSettingValue<bool>("weird-patterns");
    if (!notes && !Mod::get()->getSettingValue<bool>("route") && !Mod::get()->getSettingValue<bool>("chain"))
        return false;
    if (s.quick) return false; // al editar solo interesa la ventana
    s.follow = find(s.index, true);
    if (s.follow >= s.macro.inputs.size()) return false;
    int early = static_cast<int>(std::lround(r.early * s.div));
    int late = static_cast<int>(std::lround(r.late * s.div));
    if (early + late == 0) return false;
    plan::candidates(s.cands, early, late, false);
    s.sampled = !notes;
    s.counts.clear();
    s.repeatStart=0;
    s.phase = 2;
    makeSearch(s.follow);
    return true;
}

// An edge constrained by adjacent commands can have only the zero
// offset available. Test omission before treating that as a real 1F.
static bool microCandidate() {
    auto& s=state();
    auto const& inputs=s.macro.inputs;
    auto up=opt::neighbor(inputs,s.index,1);
    if(up>=inputs.size() || inputs[up].down || inputs[up].practiceSeam) return false;
    return inputs[up].time-inputs[s.index].time<=1.0000001 || s.results.back().window<=1.;
}

static bool checkHold() {
    auto& s = state();
    auto const& in = s.macro.inputs;
    auto release = find(s.index,false);
    auto next = find(s.index,true);
    if (release < next || next == in.size()) {
        double stop = release < in.size() ? std::min(double(s.trialEnd),in[release].time) : double(s.trialEnd);
        s.tapEnd = plan::shorterRelease(in[s.index].time,stop,s.baseDiv);
        if (s.tapEnd > 0) {
            s.shortened = release;
            s.phase = 10;
            return true;
        }
    }
    return startRoute();
}

static Run const& bestRun(GJBaseGameLayer* layer) {
    auto& s = state();
    if (!s.partial && !s.last.imported && !s.cur.inputs.empty()) { s.cur.end = s.tick;
        if (s.last.inputs.empty() || (!inEditor() && s.cur.end >= s.last.end)) s.last = s.cur;
    }
    if (s.last.inputs.empty()) s.last = load(layer->m_level);
    return s.last;
}

static bool canStart(GJBaseGameLayer* layer) {
    if (!layer) { notify("Open a level or the editor"); return false; }
    auto pl = PlayLayer::get();
    if (pl && pl->m_isPracticeMode) { notify("Leave practice mode first: your practice run is kept"); return false; }
    state().macro = bestRun(layer);
    if (state().macro.inputs.empty()) { notify("No run yet: play once or pick a macro"); return false; }
    return true;
}

// muestra u oculta en el editor las ventanas medidas en el nivel
void toggleEditorWindows() {
    auto& s = state();
    if (!inEditor() || busy()) return;
    s.showInEditor = !s.showInEditor;
    s.tracking=s.showInEditor;
    s.fresh=false;
    if(s.tracking) {
        s.objects=snapshot(activeLayer());
        s.seen=levelHash(s.objects);
    } else s.objects.clear();
    s.markersDirty = true;
    if (s.showInEditor && s.results.empty()) notify("Analyze this level in play mode first");
}

// analiza y muestra el replay sin guardar nada del analisis
void quickAnalysis() {
    if (inEditor()) return notify("Quick check works in play mode");
    state().wantTemporary = !busy();
    toggleAnalysis();
}

bool playSoloMap() {
    auto& s=state();
    auto pl=PlayLayer::get();
    if(!pl || busy() || pl->m_isPracticeMode || s.solo.spans.empty() ||
       s.soloSource!=gaps::identity(s.last) || s.solo.key!=gaps::identity(s.soloRun)) return false;
    s.swapMap(s.solo);
    s.soloPlayback=s.projection=s.framegaps=true;
    s.macro=s.soloRun;
    s.queue=s.macro.inputs;
    beginBusy(Mode::Play);
    restart();
    showProjectionCard(pl);
    return true;
}

void analyzeGaps() {
    auto pl=PlayLayer::get();
    if(!pl || busy() || !canStart(pl)) return;
    auto& s=state();
    s.mapOnly=true;
    s.priorTemporary=s.temporary;s.temporary=false;
    s.previousCut=s.cutRun;s.previousPercent=s.cutPercent;s.priorEnd=s.end;
    s.swapMap(s.parked);
    projClear();
    s.buildingSource=gaps::identity(s.macro);
    s.probeBoth=pl->m_level->m_twoPlayerMode;
    s.full=true;s.restore=s.quick=s.fixing=s.libraryRun=false;
    s.cutRun=s.reportedDeath=false;
    s.cutPercent=s.bestPercent=-1;
    s.bestTick=-1;s.align=0;s.bestOffset=0;
    s.eta={};s.analysisNotice.clear();s.search.reset();
    s.end=s.macro.end;s.index=s.macro.inputs.size();
    s.started=s.clickAt=std::chrono::steady_clock::now();
    s.autoReplay=Mod::get()->getSettingValue<bool>("auto-replay");
    beginBusy(Mode::Analyze);
    s.alignReference=s.macro.imported || s.macro.stitched;
    s.phase=s.alignReference?6:5;
    if(Mod::get()->getSettingValue<bool>("hide-level")) {
        pl->m_objectLayer->setVisible(false);s.hidden=true;
    }
    fastClear();
    launch();
}

void toggleAnalysis() {
    auto& s = state();
    if (busy()) return stopBusy("Cancelled");
    auto layer = activeLayer();
    if (!canStart(layer)) return;
    s.probeBoth=layer->m_level->m_twoPlayerMode;
    save(layer->m_level, s.macro);
    s.baseDiv = subDivision();
    s.div = 1;
    s.fixing = false;
    // si se cancela, vuelve el analisis que ya estaba
    s.previousCut=s.cutRun;
    s.previousPercent=s.cutPercent;
    s.previousMap=s.gapGeneration;
    projClear();
    s.backup = s.temporary ? std::vector<Result>{} : s.results;
    s.restore = !s.backup.empty();
    s.eta = {};
    s.clickAt = std::chrono::steady_clock::now();
    s.adapt = 0;
    s.temporary = s.wantTemporary;
    s.wantTemporary = false;
    s.libraryRun=s.requestLibrary;
    s.profile=Mod::get()->getSettingValue<std::string>("precision");
    s.prior = (s.libraryRun || Mod::get()->getSettingValue<bool>("reuse-previous")) ? s.results : std::vector<Result>{};
    std::stable_sort(s.prior.begin(),s.prior.end(),[](Result const& a,Result const& b){return a.time<b.time;});
    s.results.clear();
    s.targets.clear();
    s.notes.clear();
    s.old.clear();
    s.moved.clear();
    s.broken = -1;
    s.canRepair = false;
    s.pendingShift = 0;
    s.index = 0;
    s.end = s.macro.end;
    s.full = true;
    s.feedback.clear();
    s.cutRun=s.reportedDeath=false;
    s.bestPercent=s.cutPercent=-1;
    s.analysisNotice.clear();
    s.started = std::chrono::steady_clock::now();
    beginBusy(Mode::Analyze);
    if (!inEditor() && Mod::get()->getSettingValue<bool>("hide-level")) {
        layer->m_objectLayer->setVisible(false);
        s.hidden = true;
    }
    bool resumed = resumeAnalysis(layer->m_level);
    if (!prepare()) return stopBusy("Nothing to measure");
    fastClear();
    if (needReference()) s.phase = 5;
    s.autoReplay = !inEditor() && Mod::get()->getSettingValue<bool>("auto-replay");
    if (!resumed && (s.macro.imported || s.macro.stitched)) {
        s.phase = 6;
        s.alignReference=needReference();
        s.align = 0;
        s.bestTick = -1;
        s.end = s.macro.end;
    }
    launch();
    notify(fmt::format("Analyzing {} inputs", s.macro.inputs.size()));
}

// Optimization runs from the start without a checkpoint or an early rejoin.
// The live macro and all measured windows stay untouched.
static void optimizeNext() {
    auto& s = state();
    auto& job = s.optimization;
    while (job.next()) {
        if (opt::render(s.analyzed.inputs, job, s.queue)) return restart();
        job.report(false);
    }
    if (job.accepted.empty()) return stopBusy("No verified improvement found");
    auto pl = PlayLayer::get();
    if (!pl) return stopBusy("Level closed");
    auto dir = saveDir() / "importar";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return stopBusy("Cannot create macro folder");
    auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    auto writeCopy = [&](char const* name, Run run) {
        run.imported = true;
        auto path = dir / fmt::format("{}-{}-{}.afw.json", name, pl->m_level->m_levelID.value(), stamp);
        if (std::filesystem::exists(path, ec) || ec) return false;
        return utils::file::writeString(utf(path), runJson(run).dump(matjson::NO_INDENTATION)).isOk();
    };
    if (!writeCopy("Original", s.analyzed) || !writeCopy("Optimized", s.optimized))
        return stopBusy("Could not save macro copies");
    auto moved = std::count_if(job.accepted.begin(), job.accepted.end(),
        [](opt::Change const& c) { return c.kind == opt::Kind::Move; });
    auto text = fmt::format("Saved in Macros: {} fewer clicks, {} retimed", job.accepted.size()-moved, moved);
    stopBusy(text.c_str());
}

void pathfinder() {
    auto pl=PlayLayer::get();
    auto& s=state();
    if(busy()) return;
    if(!pl || pl->m_isPracticeMode || pl->m_isPlatformer)
        return notify("Pathfinder requires a classic level in normal mode");
    s.full=s.quick=s.restore=false;
    s.phase=routePhase;
    s.autoReplay=false;
    s.search.reset();
    beginBusy(Mode::Analyze);
    fastClear();
    if(!Mod::get()->getSettingValue<bool>("pathfinder-live") &&
       Mod::get()->getSettingValue<bool>("hide-level")) {
        pl->m_objectLayer->setVisible(false);
        s.hidden=true;
    }
    startRouteSearch(pl);
}

void optimizeMacro() {
    auto& s = state();
    auto pl = PlayLayer::get();
    if (busy()) return;
    if (!pl || pl->m_isPracticeMode) return notify("Open the level in normal mode");
    if (s.results.empty() || s.analyzed.inputs.empty() || s.temporary ||
        std::any_of(s.results.begin(), s.results.end(), [](Result const& r) { return r.stale; }))
        return notify("Run Analyze first to update the route");
    s.optimization = opt::plan(s.analyzed.inputs, s.results);
    if (s.optimization.edits.empty()) return notify("No candidates found. Review Options > Click checks");
    s.optimized = s.analyzed;
    s.queue = s.analyzed.inputs;
    s.full = s.quick = s.restore = false;
    s.phase = 9;
    beginBusy(Mode::Analyze);
    fastClear();
    if (Mod::get()->getSettingValue<bool>("hide-level")) {
        pl->m_objectLayer->setVisible(false);
        s.hidden = true;
    }
    restart();
}

static void verifyRoute() {
    auto& s = state();
    auto& job = s.optimization;
    int end = std::max(1, s.analyzed.end - 1);
    // Imported files may end well before the finish line. Only a real
    // completion qualifies for a completed run. Partial runs use their end.
    bool reached = s.completed || (!s.analyzed.completed && s.tick >= end);
    if (!s.dead && !reached && s.tick < end + 14400) return;
    bool passed = reached && (!s.dead || (!s.analyzed.completed && s.deathTick >= end));
    if (!job.attempts) {
        if (!passed) return stopBusy("Original run failed verification. Analyze again");
    } else {
        job.report(passed);
        if (passed) {
            s.optimized.inputs = s.queue;
            if (s.completed) {
                s.optimized.completed = true;
                s.optimized.end = s.tick;
            } else {
                s.optimized.completed = false;
                s.optimized.end = s.analyzed.end;
            }
        }
    }
    optimizeNext();
}

void stopSong() { FMODAudioEngine::sharedEngine()->stopAllMusic(true); }

void playSong() {
    auto pl = PlayLayer::get();
    if (!pl) return;
    stopSong();
    state().allowMusic = true;
    pl->startMusic();
    state().allowMusic = false;
    videoMusic();
}

bool beginReplayGaps() {
    auto& s=state();
    auto pl=PlayLayer::get();
    if(!pl || s.mode!=Mode::Play || s.projection || s.resetting || s.mapsOutdated ||
       s.gapSpans.empty() || !s.gapKey || gaps::identity(s.macro)!=s.gapKey ||
       !Mod::get()->getSettingValue<bool>("projections-in-replay")) return false;
    s.projection=s.framegaps=true;
    s.queue=s.macro.inputs;
    clearReplayHUD(pl);
    restart();
    showProjectionCard(pl);
    return true;
}

void togglePlayback() {
    auto& s = state();
    if (busy()) { if(beginReplayGaps()) return; return stopBusy("Stopped"); }
    if (!canStart(activeLayer())) return;
    // Normal play may have replaced the best run since the analysis.
    // Keep an explicitly imported macro selected.
    if((s.cutRun || !s.macro.imported) && !s.analyzed.inputs.empty() && !s.mapsOutdated &&
       !s.gapSpans.empty() && gaps::identity(s.analyzed)==s.gapKey)
        s.macro=s.analyzed;
    if(s.wantProjection && gaps::identity(s.macro)!=s.gapKey) {
        if(!s.analyzed.inputs.empty() && gaps::identity(s.analyzed)==s.gapKey) s.macro=s.analyzed;
        else return notify("Run Analyze for this macro first");
    }
    s.queue = s.macro.inputs;
    s.framegaps = s.projection = s.wantProjection;
    s.wantProjection = false;
    beginBusy(Mode::Play);
    restart();
    if (s.projection) return showProjectionCard(activeLayer());
    if (Mod::get()->getSettingValue<bool>("intro")) showIntro(activeLayer());
    if (s.introLeft <= 0) playSong(); // sin pantalla de inicio arranca ya
}

static void observeReference(bool died) {
    auto& s=state();
    auto pl=PlayLayer::get();
    double percent=s.deathPercent;
    if(percent<0 && pl) percent=pl->getCurrentPercent();
    if(!std::isfinite(percent) || percent<0) percent=-1;
    else percent=std::min(percent,99.99);
    if(died) {
        if(s.phase!=6 || s.deathTick>s.bestTick) s.bestPercent=percent;
        if(!s.reportedDeath) {
            s.reportedDeath=true;
            auto where=percent>=0 ? fmt::format("{:.2f}%",percent) : fmt::format("tick {}",s.deathTick);
            notify(fmt::format("Macro died at {}. Checking playable range.",where));
        }
        return;
    }
    if(s.completed) {
        s.macro.completed=true;
        s.end=s.macro.end=std::max(1,s.finishTick>0?s.finishTick:s.tick);
        s.trialEnd=s.macro.end;
        s.analysisNotice=s.reportedDeath?"Adjusted macro reached 100%":"Macro reached 100%";
    } else {
        s.macro.completed=false;
        s.end=s.macro.end=s.trialEnd;
        auto where=percent>=0 ? fmt::format("{:.2f}%",percent) : fmt::format("tick {}",s.tick);
        s.analysisNotice=fmt::format("No finish detected - analyzing only to {}",where);
    }
    if(s.phase!=6 || s.align==0) notify(s.analysisNotice);
}

// Despues de cada update del juego: termino la prueba?
void stepBusy(GJBaseGameLayer* layer) {
    auto& s = state();
    if (s.mode == Mode::Play) {
        bool finished=s.completed || (s.macro.end>0 && s.tick>=s.macro.end);
        if((finished || s.dead) && beginReplayGaps()) return;
        if (s.dead || finished) stopBusy(s.dead ? "The run died" : "Replay finished");
        return;
    }
    if(s.mode==Mode::Analyze && s.phase==routePhase) return stepRoute();
    if (s.mode == Mode::Analyze && s.phase == 9) return verifyRoute();
    if (s.mode != Mode::Analyze || (!s.search && !s.mapOnly)) return;
    if (s.retryRoute) { s.gapTrial.clear(); s.trial.clear(); return launch(); }
    int end = s.trialEnd;
    // Finishing in the middle of a four-tick update is not proof that
    // the displaced input was delivered. Account for queued subframes too.
    if(s.completed && !s.cache.hit && (s.phase==0 || s.phase==2) && !fastChecking()) {
        const auto& key=s.macro.inputs[s.phase==2?s.follow:s.index];
        const double at=key.time+double(s.search->offset)/s.div;
        auto matches=[&](Input const& e) {
            return e.p1==key.p1 && e.button==key.button && e.down==key.down && std::abs(e.time-at)<1.e-7;
        };
        const auto& pending=s.pending[key.p1?0:1];
        auto delivered=s.queue.begin()+std::min(s.next,s.queue.size());
        auto first=std::lower_bound(s.queue.begin(),delivered,at-1.e-7,
            [](Input const& e,double time){return e.time<time;});
        if(std::none_of(first,delivered,matches) ||
           std::any_of(pending.begin(),pending.end(),matches)) s.invalidTiming=true;
    }
    bool initial=s.full && !s.cutRun && (s.phase==5 || s.phase==6 || (s.phase==4 && s.fixing));
    bool died = s.invalidTiming || (s.dead && (initial || s.deathTick < end));
    if(s.cutRun && s.phase==5 && died) s.bestPercent=s.deathPercent;
    if(initial && (died || s.completed || s.tick>=end))
        observeReference(died);
    if (!died && !s.completed && !s.converged && !s.dead && s.tick < end) return;
    // The displaced centre is never looked up as a result. A death
    // before the follow-up still proves identical undelivered prefixes.
    if(s.phase==2 && !s.repeatStart && !s.centeredRoute && !s.search->offset &&
       !s.cache.hit && !s.invalidTiming && !s.completed && died && s.dead &&
       s.deathTick>=0 && s.deathTick+1<s.settle && s.deathTick+1<end) {
        s.cache.failedKey=s.cache.key;
        s.cache.failed={s.deathTick,s.tick,false};
    }
    if (!s.completed && !s.invalidTiming && !fastChecking())
        s.cache.remember({s.dead ? s.deathTick : -1, s.tick, s.converged});
    // Offset zero is already a complete reference replay. Commit its
    // positions only on success, otherwise retry normal alignment.
    if(s.phase==6 && s.alignReference) {
        s.alignReference=false;
        if(!died) s.phase=5;
        else {
            s.gapTrial.clear();
            s.refPos.clear(); s.refHalf.clear(); s.refLift.clear();
            fastClear();
        }
    }
    if (!s.cache.hit) projEnd(!died);

    if (s.phase == 7) {
        auto elapsed=std::chrono::steady_clock::now()-s.mapAt;
        s.eta.map.add(std::chrono::duration<double>(elapsed).count());
        s.clickAt+=elapsed;
        ++s.probeAt;
        s.phase = 0;
        if (s.index >= s.macro.inputs.size() && s.probeAt == s.probes.size()) return finish(layer);
        return launch();
    }
    if (s.phase == 6) { // does the macro survive with this offset?
        if (!died) {
            shiftMacro(s.macro.inputs, ALIGN[s.align]);
            afterAlign();
            return launch();
        }
        if (s.deathTick > s.bestTick) { s.bestTick = s.deathTick; s.bestOffset = ALIGN[s.align]; }
        if (++s.align < static_cast<int>(std::size(ALIGN))) return launch();
        shiftMacro(s.macro.inputs, s.bestOffset);
        if (!s.mapOnly && Mod::get()->getSettingValue<bool>("fix-macros")) { // mover clicks sueltos
            s.fixing = true;
            s.repairs = 0;
            s.phase = 4;
            return launch();
        }
        if (!truncateAt(s.bestTick)) return stopBusy("The macro dies right at the start: wrong level or physics");
        return launch();
    }
    if(s.phase==5 && s.full && died) {
        if(!truncateAt(s.deathTick)) return stopBusy("Macro died before any measurable input");
        return launch();
    }
    if (s.phase == 5) { // termino la pasada de referencia
        if(s.full && !s.temporary && !s.cutRun && !died && s.macro.imported && !inEditor()) learningCommit(false);
        s.referenceThrough=died ? -1 : std::min(s.trialEnd,s.tick);
        s.phase = 0;
        if (!s.temporary && !inEditor() && !died) {
            int end=s.macro.end-(s.macro.completed?0:1);
            s.probes=plan::probes(s.macro.inputs,end);
            if(s.probeBoth) {
                auto more=plan::probes(s.macro.inputs,end,false);
                s.probes.insert(s.probes.end(),more.begin(),more.end());
                std::stable_sort(s.probes.begin(),s.probes.end(),[](auto const& a, auto const& b){return a.press<b.press;});
            }
        }
        s.measured.clear();
        if(s.mapOnly) {
            plan::addMapBranches(s.probes,s.macro.inputs,s.macro.end-(s.macro.completed?0:1),s.probeBoth);
            s.index=s.macro.inputs.size();
            if(s.probes.empty()) return finish(layer);
            s.phase=7;
            return launch();
        }
        if (!prepare()) return finish(layer);
        s.clickAt = std::chrono::steady_clock::now();
        return launch();
    }
    if (s.phase == 0 && fastChecking()) {
        fastVerify(died);
        return launch();
    }
    if (s.phase >= 3 && s.phase != 8 && s.phase != 10) {
        if (s.phase == 4) checkStep(died);
        else repairStep(!died);
        if (s.phase == -1) return finish(layer);
        return launch();
    }
    // In a displaced note trial, a physical death before the earliest
    // legal follow-up precedes every possible input in this branch. Do not
    // infer anything from invalid order, a skipped trial, or repeated samples.
    if(s.phase==2 && died && s.dead && s.deathTick>=0 && !s.cache.hit &&
       !s.invalidTiming && !s.repeatStart && !s.centeredRoute && s.search->allowOffCenter &&
       s.search->offset==0 && s.search->ok.empty()) {
        double first=s.macro.inputs[s.follow].time+double(s.search->lo)/s.div;
        if(s.deathTick+1<std::floor(first)) s.search->done=true;
    }
    // murio recien despues del siguiente click: probar reajustandolo, como haria un jugador
    if (s.phase == 0 && died && s.search->offset != 0) {
        size_t next = find(s.index, true);
        bool fly = s.macro.inputs[s.index].fly;
        bool canAffect=true;
        if(fly && s.dead && !s.invalidTiming && s.deathTick>=0 && next<s.macro.inputs.size()) {
            auto earliest=next;
            if(!s.adapt && s.macro.inputs[s.index].down)
                earliest=std::min(next,find(s.index,false));
            // Include the earlier of the nominal and moved release/press.
            double first=s.macro.inputs[earliest].time+std::min(0.,double(s.search->offset)/s.div);
            canAffect=s.deathTick+1>=std::floor(first);
        }
        if (canAffect && next < s.macro.inputs.size() && s.adapt + 1 < static_cast<int>(std::size(ADAPT)) &&
            (fly ? Mod::get()->getSettingValue<bool>("flex-flight")
                 : !s.invalidTiming && Mod::get()->getSettingValue<bool>("adapt-next") && s.deathTick > s.macro.inputs[next].time)) {
            ++s.adapt;
            // On a release there is no held duration to preserve. The
            // first flight retry would replay the exact failed trial.
            if(fly && s.adapt==1 && !s.macro.inputs[s.index].down) ++s.adapt;
            return launch();
        }
    }
    s.adapt = 0;
    bool more = false; // queda otra prueba para este mismo click
    bool baseline = s.phase == 0 && s.search->offset == 0 && !died;
    if (s.phase == 1) {
        auto& result = s.results.back();
        result.checked = true;
        result.extra = !died;
        result.routeChanged = s.buffer.effect >= 0;
        if(result.extra && microCandidate() &&
           s.buffer.unchanged(result.time,s.macro.inputs[opt::neighbor(s.macro.inputs,s.index,1)].time,
                              std::min(s.tick,s.trialEnd))) {
            // Preserve both commands for replay. No measured timing belongs
            // to this tap or its paired release.
            result.tag="skip";
            result.window=result.early=result.late=0;
            result.note.clear();
        } else {
            bool join = plan::joinHold(s.macro.inputs, s.index, s.buffer);
            if (!join) s.buffer.start = plan::earlyHold(s.macro.inputs, s.index);
            if (join || (s.buffer.start > 0 && s.buffer.effect > static_cast<int>(result.time))) {
                s.phase = 8;
                more = true;
            } else more = checkHold();
        }
    } else if (s.phase == 8) {
        auto& result = s.results.back();
        // When omission kills the player, a surviving continuous hold is a
        // valid replacement even if the jump now happens earlier.
        if (s.buffer.joining && !died && (!result.extra || s.buffer.confirmed(true))) {
            result.joined = result.buffered = true;
        } else if (s.buffer.joining) {
            s.buffer.joining = false;
            s.buffer.start = plan::earlyHold(s.macro.inputs, s.index);
            s.buffer.consistent = true;
            s.buffer.observed = false;
            s.buffer.changedAt = -1;
            if (s.buffer.start > 0 && s.buffer.effect > static_cast<int>(result.time))
                return launch();
        } else {
            result.buffered = s.buffer.confirmed(!died) ||
                (!result.extra && !died && s.buffer.delayed() && s.buffer.changedAt <= s.buffer.effect);
        }
        more = checkHold();
    } else if (s.phase == 10) {
        auto& r = s.results.back();
        r.holdTested = true;
        r.needsHold = died;
        more = startRoute();
    } else if (s.search->report(!died); !s.search->done) {
        more = true;
    } else if (s.phase == 0 && s.div < s.baseDiv && !s.search->desync &&
               s.search->count() <= Mod::get()->getSettingValue<double>("cbf-up-to") * s.div) {
        s.div = s.baseDiv; // ventana chica: se vuelve a medir con decimales
        makeSearch(s.index);
        more = true;
    } else if (s.phase == 2) {
        if(!s.repeatStart && !s.results.empty()) {
            auto& data=s.results.back().personal;
            data.nextTime=s.macro.inputs[s.follow].time;
            data.following.push_back(skill::Mask::capture(*s.search,s.div,double(s.cands[s.counts.size()])/s.div));
        }
        s.counts.push_back(s.search->desync ? 0 : std::min(s.search->count(), s.search->cap));
        if (s.counts.size() == s.cands.size() && !s.sampled) { // cambia segun el anterior: patron raro
            s.sampled = true;
            auto [lo, hi] = std::minmax_element(s.counts.begin(), s.counts.end());
            if (*hi - *lo >= std::max(1, s.div / 4)) {
                auto const& r = s.results.back();
                int early = static_cast<int>(std::lround(r.early * s.div)), late = static_cast<int>(std::lround(r.late * s.div));
                plan::candidates(s.cands, early, late, true);
            }
        }
        // Repeat the unshifted branch only for a plausible, uncapped variation.
        // Extra measurements must never influence which input the optimizer picks.
        std::string repeated;
        if (s.counts.size()==s.cands.size() && Mod::get()->getSettingValue<bool>("weird-patterns")) {
            if(s.repeatStart) {
                auto n=s.repeatStart;
                repeated=repeatNote(s.counts[0],s.counts[n],s.counts[n+1],s.div,s.search->cap);
                s.counts.resize(n);
                s.cands.resize(n);
                s.repeatStart=0;
            } else {
                auto [lo,hi]=std::minmax_element(s.counts.begin(),s.counts.end());
                if(*lo>0 && *hi<s.search->cap && *hi-*lo>=.2*s.div && *hi-*lo<=1.25*s.div) {
                    s.repeatStart=s.cands.size();
                    s.cands.insert(s.cands.end(),2,0);
                }
            }
        }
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
            if (Mod::get()->getSettingValue<bool>("weird-patterns") && s.counts.size() >= 2) {
                std::vector<std::pair<int, int>> order; // por posicion del click anterior
                for (size_t k = 0; k < s.counts.size(); ++k) order.push_back({s.cands[k], s.counts[k]});
                std::sort(order.begin(), order.end());
                std::vector<double> values;
                for (auto const& [at, count] : order) values.push_back(static_cast<double>(count) / s.div);
                if (!r.stale && r.tag.empty() && *lo>0 && *hi<s.search->cap)
                    s.notes[s.follow] = repeated.empty()?sampleNote(values,r.window):repeated;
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
        if (!s.quick && in.down && !r.capped && !r.desync && added.valid()) {
            if (!split.empty()) added.note=split;
            else if (!r.split && s.notes.contains(s.index)) added.note=s.notes[s.index];
        }
        added.personal.main=skill::Mask::capture(r,s.div);
        added.fine = s.div > 1;
        added.mode = in.mode;
        added.x2 = in.x2; added.y2 = in.y2; added.sharedDual=in.sharedDual;
        for (auto const& [time, shift] : s.moved)
            if (std::abs(time - added.time) < 0.01) added.shift += shift;
        if (s.broken >= 0 && std::abs(s.broken - added.time) < 0.01) added.tag = "roto";
        for (auto const& o : s.old)
            if (o.button == added.button && o.down == added.down && o.p1 == added.p1 &&
                std::abs(o.time + added.shift - added.time) < 0.5) {
                added.delta = added.window - o.window;
                if(!o.stale && o.mode==added.mode && o.time==added.time) {
                    added.habit=o.habit;
                    added.personal.samples=o.personal.samples;
                }
                break;
            }
        if (in.down && s.results.back().valid()) {
            if (!s.quick && (Mod::get()->getSettingValue<bool>("find-extra") || microCandidate())) { s.phase = 1; more = true; }
            else more = startRoute();
        }
    }
    if (!more) {
        s.div = 1;
        ++s.index;
        auto now = std::chrono::steady_clock::now();
        double took = std::chrono::duration<double>(now - s.clickAt).count();
        s.clickAt = now;
        (s.macro.inputs[s.index-1].down?s.eta.press:s.eta.release).add(took);
        if (!prepare()) {
            if (s.probeAt == s.probes.size()) return finish(layer);
            s.phase = 7;
        }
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
    return key;
}

static std::filesystem::path macroPath(GJGameLevel* level) {
    return saveDir() / fmt::format("macro-{}.json", fileKey(level));
}

matjson::Value analysisJson() {
    auto& s = state();
    auto list = matjson::Value::array();
    for (auto const& r : s.results) {
        auto o = matjson::Value::object();
        o["t"] = r.time; o["b"] = r.button; o["p1"] = r.p1; o["d"] = r.down; o["w"] = r.window;
        o["m"] = r.tag; o["e"] = r.early; o["l"] = r.late; o["x"] = r.x; o["y"] = r.y;
        o["note128"] = r.note; o["fi"] = r.fine; o["md"] = r.mode; o["dual"]=r.sharedDual; o["u"] = r.x2; o["v"] = r.y2; o["st"] = r.stale; o["sh"] = r.shift; o["dl"] = r.delta; o["cl"] = r.chainLo; o["ch"] = r.chainHi;
        o["checked"] = r.checked; o["buffered"] = r.buffered; o["joined"] = r.joined;
        o["different"] = r.routeChanged; o["holdTested"] = r.holdTested;
        o["needsHold"] = r.needsHold; o["holdChanged"] = r.holdChanged;
        o["x2"] = r.extra; o["mv"] = r.move; o["g"] = r.gain;
        o["skill1"]=r.personal.encode();
        o["n"] = r.habit.n; o["s"] = r.habit.sum; o["q"] = r.habit.sq;
        list.push(std::move(o));
    }
    auto root = matjson::Value::object();
    root["skillRevision"]=std::to_string(s.skillRevision);
    root["end"] = s.end;
    if (!s.analyzed.inputs.empty() && !s.full) root["sourceRun"] = runJson(s.analyzed);
    root["l"] = s.lstar; root["k"] = s.linked;
    root["cutRun"]=s.cutRun;
    root["cutPercent"]=s.cutPercent;
    root["mapsOutdated"]=s.mapsOutdated;
    root["gapGeneration"]=std::to_string(s.gapGeneration);
    root["hash"] = std::to_string(s.savedHash);
    root["results"] = std::move(list);
    return root;
}

void saveResults(GJGameLevel* level) {
    auto& s = state();
    if (s.results.empty() || s.temporary) return;
    if(!history::replaceSlot(saveDir() / fmt::format("analisis-{}.json", fileKey(level)),
        analysisJson().dump(matjson::NO_INDENTATION)))
        geode::log::warn("Could not update the active analysis. Previous file retained.");
}

static void finish(GJBaseGameLayer* layer) {
    auto& s = state();
    projBuild(layer->m_level);
    if(s.mapOnly) {
        if(s.gapSpans.empty()) return stopBusy("No playable section to map");
        s.solo={};
        s.swapMap(s.solo);
        s.soloRun=s.macro;s.soloSource=s.buildingSource;
        bool play=s.autoReplay;
        s.autoReplay=false;
        stopBusy("Frame Gaps ready");
        if(play) Loader::get()->queueInMainThread([]{playSoloMap();});
        return;
    }
    s.solo={};s.soloRun={};s.soloSource=0;
    // Carry the observations, never the old acceptance masks, across
    // profile changes on exactly the same macro.
    if(s.full && !s.mapsOutdated && !s.backup.empty() && !s.analyzed.inputs.empty() &&
       gaps::identity(s.analyzed)==gaps::identity(s.macro)) {
        for(auto& r:s.results) {
            auto it=std::lower_bound(s.backup.begin(),s.backup.end(),r.time,
                [](Result const& x,double t){return x.time<t;});
            for(;it!=s.backup.end() && it->time==r.time;++it)
                if(!it->stale && it->p1==r.p1 && it->down==r.down && it->button==r.button && it->mode==r.mode) {
                    r.habit=it->habit;r.personal.samples=it->personal.samples;break;
                }
        }
    }
    s.restore = false;
    for (auto const& o : s.old) {
        if (s.targets.empty() || !o.stale) continue;
        bool again = std::any_of(s.results.begin(), s.results.end(), [&](Result const& r) {
            return r.down == o.down && r.p1 == o.p1 && r.button == o.button && std::abs(r.time - r.shift - o.time) < 1.e-6;
        });
        if (!again) s.results.push_back(o);
    }
    bool const whole = s.targets.empty();
    s.full = false;
    s.targets.clear();
    plan::normalizeWindows(s.results,layer->m_level->m_twoPlayerMode);
    updatePrecision();
    if (s.quick) { s.end=s.macro.end; s.markersDirty=true; }
    s.savedHash = inEditor() ? s.seen : 0;
    s.analyzed=s.macro;
    ++s.skillEpoch;
    if (whole) { clearResume(layer->m_level); storeAnalysis(layer->m_level); }
    if (s.canRepair) { // copia de la macro original para deshacer
        auto path = macroPath(layer->m_level);
        std::error_code ec;
        std::filesystem::copy_file(path, path.string() + ".orig", std::filesystem::copy_options::skip_existing, ec);
        s.last = s.macro;
        save(layer->m_level, s.last);
    }
            std::string csv = "n,frame,boton,jugador,tipo,ventana,marca,necesario,buffer_confirmado,hold\n";
            int n = 0;
            for (auto const& x : s.results) csv += fmt::format("{},{:.4f},{},{},{},{},{},{},{},{}\n",
                ++n, x.time, x.button, x.p1 ? 1 : 2, x.down ? "press" : "release", x.tag=="skip"?std::string{}:fmt::format("{:.4f}",x.window), x.tag,
                !x.checked || x.stale ? "" : x.extra ? (x.routeChanged ? "ruta" : "no") : "si",
                !x.checked || x.stale ? "" : x.joined ? "keep" : x.buffered ? "buffer" : "no",
                !x.holdTested || x.stale ? "" : x.needsHold ? "si" : x.holdChanged ? "ruta" : "no");
            if (!s.temporary) (void) utils::file::writeString(utf(saveDir() /
                fmt::format("resultados-{}.csv", fileKey(layer->m_level))), csv);
            saveResults(layer->m_level);
            if (!s.cutRun && (s.macro.imported || s.macro.stitched)) { s.last = s.macro; save(layer->m_level, s.last); }
    bool replay = s.autoReplay && !s.canRepair;
    s.autoReplay = false;
    stopBusy("Analysis finished");
    if (Mod::get()->getSettingValue<bool>("done-sound"))
        FMODAudioEngine::sharedEngine()->playEffect("highscoreGet02.ogg");
    if (replay) Loader::get()->queueInMainThread([] { if (!busy()) togglePlayback(); });
}

// recalcula desde el primer click desactualizado (editor)
static void measureEdits(std::set<size_t> const* picks) {
    auto& s = state();
    auto layer = activeLayer();
    if (busy() || !layer || !inEditor()) return;
    size_t first = 0;
    while (first < s.results.size() && !s.results[first].stale) ++first;
    if (first == s.results.size()) return notify("Nothing is outdated");
    if(!s.analyzed.inputs.empty()) s.macro=s.analyzed;
    else if (!canStart(layer)) return;
    s.notes.clear();
    s.old = s.results;
    s.prior.clear();
    s.baseDiv = subDivision();
    s.div = 1;
    s.fixing = false;
    s.targets.clear();
    s.results.clear();
    for(size_t i=0;i<s.old.size();++i) {
        auto const& r=s.old[i];
        if(r.stale && (!picks || picks->contains(i))) s.targets.push_back({r.time,r.button,r.p1,r.down});
        else s.results.push_back(r);
    }
    if(s.targets.empty()) return;
    s.index = 0;
    s.autoReplay = false;
    s.canRepair = !picks && Mod::get()->getSettingValue<std::string>("reactive") == "Repair";
    s.end = s.macro.end;
    s.started = std::chrono::steady_clock::now();
    beginBusy(Mode::Analyze);
    if (!prepare()) return stopBusy("Nothing to measure");
    s.moved.clear();
    s.broken = -1;
    s.repairs = 0;
    if (s.canRepair) s.phase = 4;
    s.quick = true;
    s.trials = 0;
    s.expected = s.canRepair ? 1 : 0;
    double lastTarget = 0;
    for (auto const& o : s.old)
        if (o.stale) {
            s.expected += static_cast<int>(o.window * s.baseDiv) + 3;
            lastTarget = std::max(lastTarget, o.time);
        }
    s.expected = std::max(1, s.expected);
    s.goal = static_cast<int>(lastTarget) + 300; // hasta aca se revisa si ahora muere
    s.end = std::min(s.macro.end, s.goal);
    fastClear();
    launch();
}

void reanalyze(){measureEdits(nullptr);}
void reanalyzeLocal(std::set<size_t> const& picks){measureEdits(&picks);}

void restoreMacro() {
    auto& s = state();
    auto layer = activeLayer();
    if (busy() || !layer) return;
    auto path = macroPath(layer->m_level);
    std::filesystem::path orig = path.string() + ".orig";
    std::error_code ec;
    if (!std::filesystem::exists(orig, ec)) return notify("There is no repair to undo");
    std::filesystem::rename(orig, path, ec);
    if(ec) return notify("Could not restore the original macro.");
    s.last = load(layer->m_level);
    s.analyzed={};
    s.cur = {};
    for (auto& r : s.results) r.stale = true;
    s.markersDirty=s.mapsOutdated=true;
    projClear();
    clearResume(layer->m_level);
    saveResults(layer->m_level);
    notify("Original macro restored");
}

void removeMacro(GJGameLevel* level) {
    std::error_code ec;
    std::filesystem::remove(macroPath(level), ec);
}

static bool matchesSelection(Run const& active,Run const& prior,bool cut) {
    if(prior.inputs.empty() || prior.inputs.size()>active.inputs.size()) return false;
    if(!cut && active.inputs.size()!=prior.inputs.size()) return false;
    return std::equal(prior.inputs.begin(),prior.inputs.end(),active.inputs.begin(),
        [](Input const& a,Input const& b) {
            return a.time==b.time && a.button==b.button && a.down==b.down && a.p1==b.p1;
        });
}

void loadResults(GJGameLevel* level) {
    auto const& bytes=level->m_levelString;
    state().skillRevision=gaps::nameKey(std::string_view(bytes.data(),bytes.size()))^
        (uint64_t(level->m_levelID.value())<<1)^uint64_t(level->m_twoPlayerMode);
    auto& s = state();
    s.solo={};s.soloRun={};s.soloSource=0;
    s.mapsOutdated=false;
    projLoad(level);
    s.last = load(level); // el run guardado sigue disponible
    auto res = utils::file::readJson(utf(saveDir() / fmt::format("analisis-{}.json", fileKey(level))));
    if (!res) { projClear(); return; }
    auto const& root=res.unwrap();
    // A new import or solved route can replace the active slot before its
    // first analysis. Do not revive a previous macro's windows on re-entry.
    if(s.last.imported && !s.last.inputs.empty() && root["sourceRun"].isObject()) {
        auto prior=parseRun(root["sourceRun"]);
        if(!matchesSelection(s.last,prior,root["cutRun"].asBool().unwrapOr(false))) {
            s.end=s.last.end;
            projClear();
            return;
        }
    }
    parseResults(root);
}

void parseResults(matjson::Value root) {
    auto& s = state();
    ++s.skillEpoch;
    bool sameRevision=root["skillRevision"].asString().unwrapOr("")==std::to_string(s.skillRevision);
    s.end = static_cast<int>(root["end"].asInt().unwrapOr(0));
    s.analyzed = root["sourceRun"].isObject() ? parseRun(root["sourceRun"]) : Run{};
    s.analysisNotice.clear();
    s.cutRun=root["cutRun"].asBool().unwrapOr(false);
    s.cutPercent=root["cutPercent"].asDouble().unwrapOr(-1.);
    if(s.cutRun && s.cutPercent>=0)
        s.analysisNotice=fmt::format("Macro died at {:.2f}% - analyzing only to {:.2f}%",s.cutPercent,s.cutPercent);
    s.mapsOutdated=root["mapsOutdated"].asBool().unwrapOr(false);
    if(!root.contains("unfinished")) {
        auto generation=std::strtoull(root["gapGeneration"].asString().unwrapOr("0").c_str(), nullptr, 10);
        if(!s.mapsOutdated && generation && generation!=s.gapGeneration) {
            if(auto layer=activeLayer()) projLoad(layer->m_level,generation);
        }
        if(s.mapsOutdated || !generation || generation!=s.gapGeneration) {
            s.mapsOutdated=true;
            projClear();
        }
    }
    s.savedHash = std::strtoull(root["hash"].asString().unwrapOr("0").c_str(), nullptr, 10);
    for (auto const& o : root["results"]) {
        Result r{o["t"].asDouble().unwrapOr(0), static_cast<int>(o["b"].asInt().unwrapOr(1)),
            o["p1"].asBool().unwrapOr(true), o["d"].asBool().unwrapOr(true),
            o["w"].asDouble().unwrapOr(0), o["m"].asString().unwrapOr("")};
        r.early = o["e"].asDouble().unwrapOr(0); r.late = o["l"].asDouble().unwrapOr(0);
        r.x = static_cast<float>(o["x"].asDouble().unwrapOr(0));
        r.y = static_cast<float>(o["y"].asDouble().unwrapOr(0));
        r.note = o["note128"].asString().unwrapOr("");
        r.fine = o["fi"].asBool().unwrapOr(false);
        r.mode = static_cast<int>(o["md"].asInt().unwrapOr(0));
        r.x2 = static_cast<float>(o["u"].asDouble().unwrapOr(0));
        r.y2 = static_cast<float>(o["v"].asDouble().unwrapOr(0));
        r.sharedDual=o.contains("dual") ? o["dual"].asBool().unwrapOr(false) : (r.x2!=0 || r.y2!=0);
        r.stale = o["st"].asBool().unwrapOr(false);
        r.shift = o["sh"].asDouble().unwrapOr(0);
        r.delta = o["dl"].asDouble().unwrapOr(0);
        r.chainLo = o["cl"].asDouble().unwrapOr(-1);
        r.chainHi = o["ch"].asDouble().unwrapOr(-1);
        r.routeChanged = o["different"].asBool().unwrapOr(false);
        r.holdTested = o["holdTested"].asBool().unwrapOr(false);
        r.needsHold = o["needsHold"].asBool().unwrapOr(false);
        r.holdChanged = o["holdChanged"].asBool().unwrapOr(false);
        r.extra = o["x2"].asBool().unwrapOr(false);
        r.checked = o["checked"].asBool().unwrapOr(r.extra);
        r.buffered = o["buffered"].asBool().unwrapOr(false);
        r.joined = o["joined"].asBool().unwrapOr(false);
        r.move = o["mv"].asDouble().unwrapOr(0);
        r.gain = o["g"].asDouble().unwrapOr(0);
        if(sameRevision)r.personal=skill::Data::decode(o["skill1"].asString().unwrapOr(""));
        if(sameRevision) {
            auto n=o["n"].asInt().unwrapOr(0);
            double sum=o["s"].asDouble().unwrapOr(0),sq=o["q"].asDouble().unwrapOr(0);
            if(n>0 && n<100000000 && std::isfinite(sum) && std::isfinite(sq) && sq>=0) {
                r.habit.n=int(n);r.habit.sum=sum;r.habit.sq=sq;
            }
        }
        if(r.button<1 || r.button>3 || !std::isfinite(r.time) || r.time<0 || r.time>1.e8 ||
           !std::isfinite(r.window) || !std::isfinite(r.early) || !std::isfinite(r.late) ||
           !std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.x2) || !std::isfinite(r.y2)) continue;
        s.results.push_back(std::move(r));
    }
    s.markersDirty = true;
    s.lstar = root["l"].asDouble().unwrapOr(0);
    s.linked = root["k"].asDouble().unwrapOr(0);
    // Resume files remove the unfinished result by insertion order.
    if(!root.contains("unfinished")) {
        auto layer=activeLayer();
        auto count=s.results.size();
        plan::normalizeWindows(s.results,layer && layer->m_level && layer->m_level->m_twoPlayerMode);
        if(count!=s.results.size()) updatePrecision();
    }
}

void updatePrecision() {
    auto& s = state();
    std::vector<Timing> list;
    for (auto const& r : s.results)
        if (r.valid() && r.window > 0) list.push_back({r.time / 240.0, r.window});
    auto mod = Mod::get();
    Model model{mod->getSettingValue<double>("respawn"),
        mod->getSettingValue<double>("target-hours") * 3600.0,
        mod->getSettingValue<double>("nerve"), mod->getSettingValue<double>("fatigue")};
    s.lstar = precision(list, model);
    model.linked = true;
    s.linked = precision(list, model);
}


matjson::Value runJson(Run const& run) {
    auto root = matjson::Value::object();
    auto list = matjson::Value::array();
    for (auto const& in : run.inputs) {
        auto o = matjson::Value::object();
        if(in.practiceSeam) o["seam"]=true;
        o["t"] = in.time; o["b"] = in.button; o["p1"] = in.p1; o["d"] = in.down;
        o["x"] = in.x; o["y"] = in.y; o["h"] = in.hold; o["f"] = in.fly; o["g"] = in.mode; o["dual"]=in.sharedDual; o["u"] = in.x2; o["v"] = in.y2;
        list.push(std::move(o));
    }
    root["end"] = run.end;
    root["completed"] = run.completed;
    root["imported"] = run.imported;
    root["stitched"] = run.stitched;
    root["inputs"] = std::move(list);
    return root;
}

void save(GJGameLevel* level, Run const& run) {
    if (run.inputs.empty()) return;
    if(!history::replaceSlot(macroPath(level),runJson(run).dump(matjson::NO_INDENTATION)))
        geode::log::warn("Could not update the active macro. Previous file retained.");
}

// Keep a byte-for-byte backup of the previous slot before publishing the new one.
// An activation failure must never invalidate the independent verified export.
bool selectVerifiedRoute(GJGameLevel* level,Run const& run,std::string const& data) {
    auto slot=macroPath(level);
    std::error_code ec;
    auto old=history::read(slot);
    if(old!=data) {
        if(std::filesystem::exists(slot,ec)) {
            if(old.empty()) return false;
            auto backup=slot;
            backup+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".bak";
            if(!history::publish(backup,old)) return false;
        }
        if(ec) return false;
        if(!history::replaceSlot(slot,data)) return false;
    }
    auto& s=state();
    ++s.skillEpoch;
    s.cur={};
    s.last=run;
    s.analysisNotice.clear();
    s.temporary=s.wantTemporary=false;
    s.reportedDeath=false;
    s.cutPercent=-1;
    s.end=run.end;
    s.results.clear();
    s.analyzed={};
    s.lstar=s.linked=0;
    s.cutRun=s.mapsOutdated=s.soloPlayback=false;
    s.markersDirty=true;
    projClear();
    return true;
}

Run load(GJGameLevel* level) {
    auto res = utils::file::readJson(utf(macroPath(level)));
    return res ? parseRun(res.unwrap()) : Run{};
}

Run parseRun(matjson::Value root) {
    Run run;
    run.end = static_cast<int>(root["end"].asInt().unwrapOr(0));
    run.completed = root["completed"].asBool().unwrapOr(false);
    run.imported = root["imported"].asBool().unwrapOr(false);
    run.stitched = root["stitched"].asBool().unwrapOr(false);
    bool held[2][4] = {};
    for (auto const& o : root["inputs"]) {
        int button = static_cast<int>(o["b"].asInt().unwrapOr(1));
        bool down = o["d"].asBool().unwrapOr(false);
        auto time=o["t"].asDouble().unwrapOr(0.);
        if(button<1 || button>3 || !std::isfinite(time) || time<0 || time>1.e8 ||
           (!run.inputs.empty() && time<run.inputs.back().time)) return {};
        bool& now = held[o["p1"].asBool().unwrapOr(true) ? 0 : 1][std::clamp(button, 0, 3)];
        if (now == down || (!run.imported && o["t"].asDouble().unwrapOr(0) < 1)) continue;
        now = down;
        run.inputs.push_back({
            o["t"].asDouble().unwrapOr(0),
            static_cast<int>(o["b"].asInt().unwrapOr(1)),
            o["p1"].asBool().unwrapOr(true),
            o["d"].asBool().unwrapOr(false),
            static_cast<float>(o["x"].asDouble().unwrapOr(0)),
            static_cast<float>(o["y"].asDouble().unwrapOr(0)),
            o["h"].asBool().unwrapOr(true),
            o["f"].asBool().unwrapOr(false),
            0.f, 0.f, // x2, y2 (se cargan abajo)
            static_cast<int>(o["g"].asInt().unwrapOr(0))});
        run.inputs.back().x2 = static_cast<float>(o["u"].asDouble().unwrapOr(0));
        run.inputs.back().y2 = static_cast<float>(o["v"].asDouble().unwrapOr(0));
        auto& input=run.inputs.back();
        if(!std::isfinite(input.x) || !std::isfinite(input.y) ||
           !std::isfinite(input.x2) || !std::isfinite(input.y2)) return {};
        input.practiceSeam=run.stitched && o["seam"].asBool().unwrapOr(false);
        input.sharedDual=o.contains("dual") ? o["dual"].asBool().unwrapOr(false) : (input.x2!=0 || input.y2!=0);
    }
    return run;
}

std::string overlayText() {
    auto& s = state();
    if (s.mode != Mode::Analyze)
        return std::chrono::steady_clock::now() - s.feedbackAt < std::chrono::milliseconds(1800) ? s.feedback : std::string();
    if(s.phase==routePhase) return routeStatus();
    if (s.phase == 9) return s.optimization.attempts == 0 ? std::string("Checking original route\nF6 cancels") :
        fmt::format("Optimizing - trial {} of up to {}\n{} edits verified - F6 cancels",
            s.optimization.attempts, opt::Search::limit, s.optimization.accepted.size());
    auto seconds=std::max(0LL,static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now()-s.started).count()));
    auto calibrating=fmt::format("ETA calibrating  -  {}s elapsed",seconds);
    if(!s.quick && s.full && s.phase==5 && s.cutRun && !s.analysisNotice.empty()) return s.analysisNotice+"\n"+calibrating;
    if (!s.quick && s.phase == 6) return "Matching the macro to the level\n"+calibrating;
    if (!s.quick && s.phase == 5) return "Checking the full run\n"+calibrating;
    if (!s.quick && s.phase >= 3 && s.phase <= 4) return (s.fixing ? fmt::format("Repairing macro - {} edits",s.moved.size()) : std::string("Checking changed inputs"))+"\n"+calibrating;
    if (!s.search && !s.mapOnly) return calibrating;
    if (s.quick) {
        float done = progress();
        double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.started).count();
        return done > 0.05f ? fmt::format("Measuring the changed click {}%\nETA {:.0f}s  -  F6 cancels",
            static_cast<int>(done * 100), std::ceil(spent * (1 - done) / done))
            : "Measuring the changed click\n"+calibrating;
    }
    size_t total = s.measured.size();
    size_t at = std::lower_bound(s.measured.begin(), s.measured.end(), s.index) - s.measured.begin();
    if (at >= total && s.phase!=7) return "Finishing analysis\nETA finalizing";
    auto presses=at<total ? s.pressPrefix.back()-s.pressPrefix[at] : 0;
    int left=s.eta.remaining(presses,total-at-presses,s.probes.size()-s.probeAt);
    auto notice=s.full && !s.analysisNotice.empty()?s.analysisNotice+"\n":std::string{};
    auto stage=s.phase==7 ? fmt::format("Mapping open paths {} of {}",s.probeAt+1,s.probes.size())
                          : fmt::format("Analyzing input {} of {}",at+1,total);
    auto eta=left<0 ? calibrating : fmt::format("ETA {}m {:02d}s  -  F6 cancels",left/60,left%60);
    return notice+stage+"\n"+eta;
}

float progress() {
    auto& s = state();
    if(s.mode==Mode::Analyze && s.phase==routePhase) return routeProgress();
    if (s.mode == Mode::Analyze && s.phase == 9)
        return std::clamp(static_cast<float>(s.tick) / std::max(1,s.analyzed.end), 0.f, 1.f);
    if (s.mode == Mode::Analyze && s.quick) {
        double part = s.end > 0 ? std::min(1.0, static_cast<double>(s.tick) / s.end) : 0;
        return static_cast<float>(std::min(0.95, (std::max(0, s.trials - 1) + part) / s.expected));
    }
    if (s.mode != Mode::Analyze || s.phase == 5 || s.phase == 6 || s.macro.inputs.empty() || !s.targets.empty()) return 0;
    if(s.mapOnly) return float(s.probeAt)/std::max<std::size_t>(1,s.probes.size());
    auto at=std::lower_bound(s.measured.begin(),s.measured.end(),s.index)-s.measured.begin();
    return float(at+s.probeAt)/std::max<std::size_t>(1,s.measured.size()+s.probes.size());
}

} // namespace afw
