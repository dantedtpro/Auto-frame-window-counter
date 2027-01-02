#include "Learning.hpp"
#include "Session.hpp"
#include "DeepProfile.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/utils/cocos.hpp>

using namespace geode::prelude;

namespace afw { void sendPending(GJBaseGameLayer*, Input const&); }

static void drawOverlay(GJBaseGameLayer* layer) { afw::refreshVisuals(layer); }

static void markDeath() {
    auto& s = afw::state();
    if (!s.dead) { s.dead = true; s.deathTick = s.tick; }
}

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        if(afw::nerfSandbox) return GJBaseGameLayer::update(dt);
        if(auto pl=PlayLayer::get(); pl && static_cast<GJBaseGameLayer*>(pl)==this) afw::learningIndex(pl);
        auto& intro = afw::state().introLeft;
        if (intro > 0 && afw::activeLayer() == this) {
            intro -= afw::recording() ? 1.f / afw::videoFps() : dt; // en video cuenta por cuadro grabado
            if (intro <= 0 && afw::state().mode == afw::Mode::Play && !afw::state().framegaps) afw::playSong();
        } else if (!afw::busy() || afw::activeLayer() != this) {
            GJBaseGameLayer::update(dt);
        } else {
            // turbo (solo analisis): varios updates por cada frame dibujado
            auto budget = std::chrono::milliseconds(Mod::get()->getSettingValue<int64_t>("speed-ms"));
            auto start = std::chrono::steady_clock::now();
            bool analyzing = afw::state().mode == afw::Mode::Analyze;
            bool routing=analyzing && afw::state().phase==afw::routePhase;
            if(routing) budget=std::min(budget,std::chrono::milliseconds(14));
            do {
                if(routing && afw::continueRouteSearch()) {
                    if(afw::routeWaitingForField())break;
                    continue;
                }
                if (analyzing && afw::state().cache.hit) {
                    afw::stepBusy(this);
                    continue;
                }
                GJBaseGameLayer::update(analyzing ? 1.f / 60.f : afw::recording() ? 1.f / afw::videoFps() : dt);
                if (analyzing && !routing) afw::fastStep();
                // si el editor freno el playtest, fue una muerte
                if (afw::inEditor() && m_playbackMode != PlaybackMode::Playing) markDeath();
                afw::stepBusy(this);
            } while (analyzing && afw::state().mode == afw::Mode::Analyze &&
                     std::chrono::steady_clock::now() - start < budget);
            if (afw::state().mode == afw::Mode::Analyze && afw::inEditor()) { // la vista no se mueve
                auto& s = afw::state();
                m_objectLayer->setPosition(s.camera);
                m_objectLayer->setScale(s.zoom);
                m_player1->setVisible(false);
                m_player2->setVisible(false);
            }
        }
        drawOverlay(this);
        if (afw::recording() && afw::activeLayer() == this) afw::captureFrame(1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (dt > 0 && !isHalfTick && (!afw::busy() || afw::activeLayer()==this)) {
            auto& s = afw::state();
            // A render update can span several commands past the end event.
            if(s.mode==afw::Mode::Analyze && s.phase==afw::routePhase &&
               (s.resetting || s.dead || s.completed))
                return GJBaseGameLayer::processCommands(dt,isHalfTick,isLastTick);
            if (s.accum > 0) s.fullStep = s.accum;
            s.accum = 0;
            ++s.tick;
            if(afw::nerfSandbox) {
                if(!s.resetting && !s.dead) afw::inject(this);
            } else if (s.mode==afw::Mode::Analyze && s.phase==afw::routePhase) {
                if(auto pl=PlayLayer::get(); pl && !s.resetting && !s.completed && !s.dead)
                    afw::sampleFlight(pl,s.tick-1);
                if(!s.resetting && !s.completed && !s.dead) afw::inject(this);
            }
            else {
                if(s.mode==afw::Mode::Analyze && s.full && !s.resetting && !s.dead && !s.completed &&
                   (s.phase==5 || s.alignReference) && s.macro.imported && !s.temporary)
                    if(auto pl=PlayLayer::get();pl && static_cast<GJBaseGameLayer*>(pl)==this) afw::learningTick(pl,s.tick-1);
                afw::projTick(this);
                if (afw::busy() && !s.completed && !s.dead && !s.resetting) { afw::fastTick(); afw::inject(this); }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& s = afw::state();
        // durante replay/analisis se ignoran los clicks del usuario
        if (afw::busy() && !s.injecting && !s.resetting) return;
        if (!afw::busy()) afw::record(this, down, button, isPlayer1);
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(PlayerObject) {
    static void onModify(auto& self) {
        // despues de CBF, para ver los pasos ya partidos
        (void) self.setHookPriority("PlayerObject::update", Priority::Late);
    }

    void playerDestroyed(bool noEffects) {
        auto editor = LevelEditorLayer::get();
        bool mine = !PlayLayer::get() && editor &&
            (this == editor->m_player1 || this == editor->m_player2);
        if (mine) {
            if (afw::busy()) markDeath();
            else {
                if (!afw::state().dead) afw::deathReport(true); // antes de cerrar el intento
                afw::closeAttempt(false);
                afw::state().dead = true;
            }
        }
        PlayerObject::playerDestroyed(noEffects || (mine && afw::busy()));
    }

    void update(float dt) {
        auto layer = m_gameLayer;
        if (!layer || (this != layer->m_player1 && this != layer->m_player2))
            return PlayerObject::update(dt);

        auto& s = afw::state();
        int who = this == layer->m_player1 ? 0 : 1;
        if (afw::busy() && !s.pending[who].empty()) {
            auto list = std::move(s.pending[who]);
            s.pending[who].clear();
            double done = 0;
            for (auto const& in : list) {
                double frac = in.time - std::floor(in.time);
                if (frac > done) {
                    PlayerObject::update(static_cast<float>(dt * (frac - done)));
                    layer->checkCollisions(this, 0.f, true);
                    done = frac;
                }
                afw::sendPending(layer, in);
            }
            return PlayerObject::update(static_cast<float>(dt * (1.0 - done)));
        }
        PlayerObject::update(dt);
        if (who == 0) s.accum += dt;
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        auto& s = afw::state();
        afw::clearRoutePreview();
        afw::clearRoute();
        s = afw::State{};
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        afw::learningOpen(this);
        afw::loadResults(level);
        return true;
    }

    void resetLevel() {
        auto& session=afw::state();
        if (session.mode==afw::Mode::Play && !session.resetting) {
            if(session.projection && session.introLeft>0) return;
            if(afw::beginReplayGaps()) return;
            return afw::stopBusy(nullptr);
        }

        if (session.mode==afw::Mode::Analyze && !session.resetting && session.phase==afw::routePhase) {
            if(!session.completed) markDeath();
            return;
        }
        afw::closeAttempt(false);
        afw::startAttempt();
        bool previous=session.checkpointIO;
        session.checkpointIO=true;
        // Restore the level counters immediately, including the final reset
        // during stopBusy. Leave actual user resets and global stats alone.
        bool simulation=afw::busy() && session.resetting;
        PlayLayer::resetLevel();
        if(simulation && m_level) {
            m_level->m_attempts=session.attempts;
            m_level->m_jumps=session.jumps;
            m_level->m_clicks=session.clicks;
        }
        session.checkpointIO=previous;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (afw::busy() && (!object || object != m_anticheatSpike)) {
            auto& s = afw::state();
            if(s.resetting || s.introLeft>0 || (s.completed && s.mode==afw::Mode::Analyze && s.phase==afw::routePhase)) return;
            if (!s.dead) {
                if(s.mode==afw::Mode::Analyze && s.phase==afw::routePhase)
                    afw::routeCollision(player && player==m_player2,object?object->m_objectID:0);
                if(s.mode==afw::Mode::Analyze && s.full && (s.phase==4 || s.phase==5 || s.phase==6))
                    s.deathPercent=getCurrentPercent();
                s.dead = true; s.deathTick = s.tick;
            }
            return; // sin animacion ni stats
        }
        // Read the live collision box before the engine changes the object.
        // Commit only if the native call actually killed a player.
        bool normal=!afw::nerfSandbox && !afw::busy() && !afw::state().dead &&
            !afw::state().resetting && !m_isPracticeMode &&
            (!object || object!=m_anticheatSpike);
        auto impact=normal?afw::captureImpact(this,object,
            player && player==m_player2?2:player && player==m_player1?1:0,getCurrentPercent()):afw::skill::Impact{};
        PlayLayer::destroyPlayer(player, object);
        if (!afw::busy() && ((m_player1 && m_player1->m_isDead) ||
            (player && player==m_player2 && m_gameState.m_isDualMode && player->m_isDead))) {
            auto& s = afw::state();
            if (!s.dead && normal) afw::deathReport(true,impact); // antes de cerrar el intento
            afw::closeAttempt(false);
            s.dead = true; // ignora clicks hasta reiniciar
        }
    }

    // The normal end sequence schedules levelComplete on the render clock.
    // Turbo trials use the engine's end event, without queuing that animation
    // or letting its callback finish an unrelated attempt after a reset.
    void playEndAnimationToPos(CCPoint position) {
        auto& s=afw::state();
        if (afw::busy() && !s.resetting) {
            if(!s.completed && s.mode==afw::Mode::Analyze && s.phase==afw::routePhase)
                afw::captureRouteFinish(this);
            if(!s.completed) s.finishTick=s.tick;
            s.completed=true;
            return;
        }
        PlayLayer::playEndAnimationToPos(position);
    }

    void levelComplete() {
        if (afw::busy()) {
            auto& s=afw::state();
            if(!s.resetting && s.introLeft<=0 && !s.completed) {
                if(s.mode==afw::Mode::Analyze && s.phase==afw::routePhase)
                    afw::captureRouteFinish(this);
                s.finishTick=s.tick;s.completed=true;
            }
            return;
        }
        if(!afw::state().dead && !afw::state().resetting && !afw::nerfSandbox) afw::deathReport(false);
        afw::closeAttempt(true);
        afw::state().dead = true;
        afw::save(m_level, afw::state().last);
        PlayLayer::levelComplete();
    }

    void loadFromCheckpoint(CheckpointObject* object) {
        auto& s=afw::state();
        bool previous=s.checkpointIO;
        s.checkpointIO=true;
        PlayLayer::loadFromCheckpoint(object);
        s.checkpointIO=previous;
        if(afw::busy()) {
            if(s.resetting && s.phase!=afw::routePhase) s.loadedCheckpoint=object;
            return;
        }
        if(!m_isPracticeMode) return;
        auto saved=s.practice.find(object);
        s.cur={};
        s.accum=s.fullStep=0;
        s.restoredAt=-1;
        s.restoredInputs=0;
        for(auto& lane:s.held) for(auto& key:lane) key=false;
        auto tick=s.checkpoints.find(object);
        if(tick!=s.checkpoints.end()) s.tick=s.from=tick->second;
        s.partial=saved==s.practice.end() || !Mod::get()->getSettingValue<bool>("record-practice");
        if(!s.partial) {
            s.tick=s.from=s.restoredAt=saved->second.tick;
            s.cur.inputs=saved->second.inputs;
            s.restoredInputs=s.cur.inputs.size();
            s.cur.stitched=true;
            for(auto const& in:s.cur.inputs)
                if(in.button>=1 && in.button<=3) s.held[in.p1?0:1][in.button]=in.down;
        }
    }

    void storeCheckpoint(CheckpointObject* checkpoint) {
        auto& s=afw::state();
        bool previous=s.checkpointIO;
        s.checkpointIO=true;
        PlayLayer::storeCheckpoint(checkpoint);
        s.checkpointIO=previous;
        if(!checkpoint || afw::busy() || !m_isPracticeMode) return;
        s.checkpoints[checkpoint]=s.tick;
        if(s.partial || !Mod::get()->getSettingValue<bool>("record-practice")) s.practice.erase(checkpoint);
        else s.practice[checkpoint]={s.tick,s.cur.inputs};
        // Never retain old input vectors for removed practice checkpoints.
        if(m_checkpointArray && s.checkpoints.size()>m_checkpointArray->count()+8) {
            std::set<CheckpointObject*> live{checkpoint};
            for(auto cp:CCArrayExt<CheckpointObject*>(m_checkpointArray)) live.insert(cp);
            std::erase_if(s.checkpoints,[&](auto const& item){return !live.contains(item.first);});
            std::erase_if(s.practice,[&](auto const& item){return !live.contains(item.first);});
        }
    }

    // analizando no se dibuja el nivel: se saltea ese trabajo
    void updateVisibility(float dt) {
        auto const& s=afw::state();
        if (s.mode == afw::Mode::Analyze && s.hidden && s.phase!=afw::routePhase) return;
        PlayLayer::updateVisibility(dt);
    }

    void updateProgressbar() {
        auto& s=afw::state();
        if (s.mode != afw::Mode::Analyze || s.phase==afw::routePhase || (s.full && (s.phase==5 || s.phase==6 || s.phase==4))) PlayLayer::updateProgressbar();
    }

    void startMusic() {
        if (!afw::busy() || afw::state().allowMusic) PlayLayer::startMusic();
    }

    void onQuit() {
        if (afw::busy()) afw::stopBusy(nullptr);
        afw::closeAttempt(false);
        afw::save(m_level, afw::state().last);
        afw::saveResults(m_level);
        afw::clearReplayHUD(this);
        PlayLayer::onQuit();
    }
};

class $modify(AFWEditor, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        if(afw::nerfSandbox) return LevelEditorLayer::init(level,noUI);
        afw::clearRoutePreview();
        afw::clearRoute();
        afw::state() = afw::State{};
        if (!LevelEditorLayer::init(level, noUI)) return false;
        afw::loadResults(level);
        this->schedule(schedule_selector(AFWEditor::watch), 0.5f);
        return true;
    }

    void watch(float) { afw::watchLevel(); }

    void playerTookDamage(PlayerObject* player) {
        if(afw::nerfSandbox && !afw::state().resetting) markDeath();
        LevelEditorLayer::playerTookDamage(player);
    }

    void onPlaytest() {
        afw::startAttempt();
        LevelEditorLayer::onPlaytest();
    }

    void onStopPlaytest() {
        if (afw::busy()) {
            if (!afw::state().resetting) markDeath(); // lo freno el juego
        } else {
            afw::closeAttempt(false);
            afw::save(m_level, afw::state().last);
            afw::saveResults(m_level);
        }
        LevelEditorLayer::onStopPlaytest();
    }

    void postUpdate(float dt) {
        LevelEditorLayer::postUpdate(dt);
        if(!afw::nerfSandbox) drawOverlay(this);
    }
};

class $modify(EditorUI) {
    void onStopPlaytest(CCObject* sender) {
        // sender != nullptr: lo toco el usuario, se cancela todo
        if (sender && afw::busy()) return afw::stopBusy("Cancelled");
        EditorUI::onStopPlaytest(sender);
    }
};

static CCMenu* addLogoButton(CCNode* parent, geode::Function<void()> resume) {
    auto sprite = CCSprite::create("afw-button.png"_spr);
    auto menu = CCMenu::create(); // un solo menu: los botones no se pisan
    menu->setPosition({26.f, 26.f});
    parent->addChild(menu, 20);
    if (!sprite) return menu;
    sprite->setScale(34.f / sprite->getContentWidth());
    auto button = CCMenuItemExt::createSpriteExtra(sprite,
        [resume = std::move(resume)](auto) mutable { afw::openMenu(std::move(resume)); });
    button->setID("menu-button"_spr);
    menu->addChild(button);
    return menu;
}

class $modify(EditorPauseLayer) {
    void customSetup() {
        EditorPauseLayer::customSetup();
        auto menu = addLogoButton(this, [this] { this->onResume(nullptr); });
        auto text = [] { return afw::state().showInEditor ? "Windows: On" : "Windows: Off"; };
        auto sprite = ButtonSprite::create(text(), "bigFont.fnt", "GJ_button_01.png", 0.8f);
        sprite->setScale(0.4f);
        auto toggle = CCMenuItemExt::createSpriteExtra(sprite, [sprite, text](CCMenuItemSpriteExtra* item) {
            afw::toggleEditorWindows();
            sprite->setString(text());
            item->updateSprite(); // el area de toque sigue al texto nuevo
        });
        toggle->setPosition({16.f, 36.f}); // arriba del logo
        menu->addChild(toggle);
    }
};

class $modify(GameStatsManager) {
    void incrementStat(char const* key, int amount) {
        if (!afw::busy()) GameStatsManager::incrementStat(key, amount);
    }
};

class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        addLogoButton(this, [this] { this->onResume(nullptr); });
    }
};

static afw::ProfileSelection& selectionState() {
    static afw::ProfileSelection profile{Mod::get()->getSettingValue<std::string>("precision")=="Deep"};
    return profile;
}

void afw::selectPrecision(std::string const& name) {
    auto mod=Mod::get();
    if(mod->getSettingValue<std::string>("precision")==name) return;
    auto& selected=selectionState();
    mod->setSettingValue<std::string>("precision",name);
    // Apply the transition before starting the job, even for deferred listeners.
    selected.select(mod,name);
}

$on_mod(Loaded) {
    (void)selectionState();
    listenForSettingChanges<std::string>("precision", [](std::string_view value) {
        selectionState().select(Mod::get(),value);
    });
    listenForKeybindSettingPresses("key-analyze", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) afw::toggleAnalysis();
    });
    listenForKeybindSettingPresses("key-recalc", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) afw::reanalyze();
    });
    listenForKeybindSettingPresses("key-video", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) afw::recordVideo();
    });
    listenForKeybindSettingPresses("key-play", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) afw::togglePlayback();
    });
}
