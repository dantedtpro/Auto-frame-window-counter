#include "Session.hpp"
#include <memory>
#include <Geode/binding/FMODAudioEngine.hpp>
#include "SmartNerf.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/utils/cocos.hpp>
#include <Geode/binding/UndoObject.hpp>
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>

using namespace geode::prelude;

namespace afw {
namespace {
using namespace nerf;
using Clock=std::chrono::steady_clock;

// Native playtests consult GameManager even on a detached layer. Restore
// both slots before yielding to Cocos. Never put a trial in the live scene.
struct Slots {
    GameManager* gm=GameManager::get();
    LevelEditorLayer* editor=gm->m_levelEditorLayer;
    GJBaseGameLayer* game=gm->m_gameLayer;
    State* previous=nerfSandbox;
    FMODAudioEngine* audio=FMODAudioEngine::sharedEngine();
    float music=audio->getBackgroundMusicVolume(), effects=audio->getEffectsVolume();
    Slots(State& scratch,LevelEditorLayer* layer) {
        audio->setBackgroundMusicVolume(0);audio->setEffectsVolume(0);
        nerfSandbox=&scratch;
        gm->m_levelEditorLayer=layer;
        gm->m_gameLayer=layer;
    }
    ~Slots() {
        gm->m_gameLayer=game;
        gm->m_levelEditorLayer=editor;
        nerfSandbox=previous;
        audio->setBackgroundMusicVolume(music);audio->setEffectsVolume(effects);
    }
};

struct Pose {
    float x,y,size;
    double vy;
    int mask;
    bool operator==(Pose const&) const=default;
};
Pose pose(PlayerObject* p) {
    return {p->getPositionX(),p->getPositionY(),p->m_vehicleSize,double(p->m_yVelocity),
        int(p->m_isShip)+2*p->m_isDart+4*p->m_isSwing+8*p->m_isUpsideDown+
        16*p->m_isRobot+32*p->m_isSpider+64*p->m_isBird+128*p->m_isBall+256*p->m_isOnGround+512*p->m_isDashing+1024*p->m_wasTeleported};
}
struct Frame {
    int tick;
    bool dual;
    Pose a,b;
    bool operator==(Frame const&) const=default;
};

// Trigger controllers stay in the native simulation. Their driven objects
// can be moved at their initial transform, without rewriting group links.
bool editable(GameObject* o) {
    return !o->m_isTrigger && !o->m_isSpawnOrderTrigger &&
        o->m_objectID!=901 && o->m_objectID!=1268 &&
        o->m_objectType!=GameObjectType::Decoration && !o->m_isNoTouch &&
        std::isfinite(o->m_customScaleX) && std::isfinite(o->m_customScaleY);
}
auto placement(GameObject* o) {
    return std::tuple{o->m_objectID,o->getPositionX(),o->getPositionY(),
        o->getRotationX(),o->getRotationY(),o->m_customScaleX,o->m_customScaleY,
        o->isFlipX(),o->isFlipY(),o->m_groupCount,o->m_linkedGroup,
        o->m_editorLayer,o->m_editorLayer2};
}
using Placement=decltype(placement(nullptr));
auto instances(LevelEditorLayer* ed) {
    std::map<Placement,GameObject*> out;
    for(auto o:CCArrayExt<GameObject*>(ed->m_objects)) {
        auto [it,unique]=out.emplace(placement(o),o);
        if(!unique) it->second=nullptr;
    }
    return out;
}
bool locked(LevelEditorLayer* ed,GameObject* o) {
    return (o->m_editorLayer>=0 && ed->isLayerLocked(o->m_editorLayer)) ||
        (o->m_editorLayer2>0 && ed->isLayerLocked(o->m_editorLayer2));
}
using Identity=std::tuple<int,int,float,float,GameObject*>;
auto identities(LevelEditorLayer* ed) {
    std::vector<Identity> out;
    for(auto o:CCArrayExt<GameObject*>(ed->m_objects))
        out.emplace_back(o->m_uniqueID,o->m_objectID,o->getPositionX(),o->getPositionY(),o);
    std::sort(out.begin(),out.end());
    return out;
}

// Native IDs are allocated anew in the clone. Compare the complete multiset
// of transforms, then resolve each edited instance by its unique placement.
auto layout(LevelEditorLayer* ed) {
    std::vector<Placement> items;
    items.reserve(ed->m_objects->count());
    for(auto o:CCArrayExt<GameObject*>(ed->m_objects)) items.push_back(placement(o));
    std::sort(items.begin(),items.end());
    return items;
}

void transform(LevelEditorLayer* ed,GameObject* o,float x,float y,float sx,float sy) {
    if(o->getPositionX()!=x || o->getPositionY()!=y)
        ed->m_editorUI->moveObject(o,{x-o->getPositionX(),y-o->getPositionY()});
    if(o->m_customScaleX!=sx || o->m_customScaleY!=sy) {
        o->updateCustomScaleX(sx);
        o->updateCustomScaleY(sy);
    }
    o->updateStartValues();
    o->setObjectRectDirty(true);
    o->m_isOrientedBoxDirty=true;
    ed->updateObjectSection(o);
    (void)o->getObjectRect();
}

struct TrialEditor : LevelEditorLayer {
    bool setupCopy(GJGameLevel* level) { return init(level,false); }
};
struct SearchJob {
    bool rebuild=false,rechecking=false;
    std::vector<nerf::Window> expected;
    LevelEditorLayer* owner=nullptr;
    LevelEditorLayer* copy=nullptr;
    State scratch{};
    Run source;
    std::string setup,reason,edited;
    Clock::time_point checked{};
    std::vector<Placement> proposed,locations;
    std::vector<Ref<GameObject>> retained;
    bool captureLayout() {
        auto expectedLayout=layout(owner);
        locations.clear();
        for(auto o:objects) locations.push_back(placement(o));
        for(auto i:edits[candidate].ids) {
            auto it=std::find(expectedLayout.begin(),expectedLayout.end(),placement(live[i]));
            if(it==expectedLayout.end()) return false;
            *it=locations[i];
        }
        std::sort(expectedLayout.begin(),expectedLayout.end());
        proposed=layout(copy);
        if(proposed!=expectedLayout) return false;
        edited=copy->getLevelString();
        return !edited.empty() && edited!=setup;
    }
    std::vector<Identity> stamp;
    std::vector<nerf::Target> targets;
    struct Match { GameObject* original; GameObject* shadow; float distance; };
    std::vector<Match> pool;
    std::vector<Frame> winner;
    int skipped=0;
    std::string rejection;
    // Sample actual runtime positions, including after portals or group moves.
    void observe(Frame const& f) {
        const double dt=f.tick-source.inputs[audit.keys.front()].time;
        if(dt < -24 || f.tick>sectionEnd) return;
        for(auto& item:pool) {
            auto o=item.shadow;
            auto box=o->getObjectRect();
            auto distance=[&](Pose const& p) {
                float dx=std::max({0.f,box.origin.x-p.x,p.x-box.origin.x-box.size.width});
                float dy=std::max({0.f,box.origin.y-p.y,p.y-box.origin.y-box.size.height});
                return std::max(dx,dy);
            };
            item.distance=std::min(item.distance,distance(f.a));
            if(f.dual) item.distance=std::min(item.distance,distance(f.b));
        }
    }
    void collect() {
        std::erase_if(pool,[](auto const& m){return m.distance>72.f;});
        std::sort(pool.begin(),pool.end(),[](auto const& a,auto const& b){
            return placement(a.original)<placement(b.original);
        });
        for(auto const& m:pool) {
            auto o=m.original;
            live.push_back(o);objects.push_back(m.shadow);
            auto r=o->getObjectRect();
            bounds.push_back(r);
            targets.push_back({o->m_uniqueID,o->getPositionX(),o->getPositionY(),o->m_objectID,
                o->m_customScaleX,o->m_customScaleY,
                o->m_objectType==GameObjectType::Hazard && !o->m_groupCount &&
                o->m_customScaleX>0 && o->m_customScaleY>0});
        }
        pool.clear();
        edits=proposals(targets);
    }
    std::vector<GameObject*> live,objects;
    std::vector<CCRect> bounds;
    std::vector<Edit> edits;
    std::vector<Frame> trace;
    Audit audit;
    size_t candidate=0,compared=0;
    int idle=0,attempts=0,sectionEnd=0;

    bool running=false,playing=false,ready=false,diverged=false;
    bool unchanged() const {
        if(!owner || owner!=LevelEditorLayer::get() || PlayLayer::get() || busy() ||
           owner->m_playbackMode!=PlaybackMode::Not || !owner->m_editorUI || !owner->m_objects ||
           identities(owner)!=stamp || owner->getLevelString()!=setup) return false;
        auto const& s=state();
        auto const& current=s.analyzed.inputs.empty()?s.last:s.analyzed;
        return current.completed && !s.temporary && gaps::identity(current)==gaps::identity(source) &&
            std::none_of(live.begin(),live.end(),[&](auto o){return !editable(o)||locked(owner,o);});
    }
    void stopTrial() {
        scratch.resetting=true;
        if(copy && copy->m_playbackMode!=PlaybackMode::Not) copy->onStopPlaytest();
        playing=false;
    }
    void dispose() {
        if(!copy) return;
        Slots guard(scratch,copy);
        stopTrial();
        retained.clear();
        copy->cleanup();
        copy->release();
        copy=nullptr;
        objects.clear();
    }
    ~SearchJob(){dispose();}
    void fail(std::string text) {
        reason=std::move(text);running=ready=false;
    }
    bool createCopy() {
        scratch.mode=Mode::Analyze;
        scratch.phase=12;
        scratch.resetting=true;
        auto level=GJGameLevel::create();
        if(!level) return false;
        level->copyLevelInfo(owner->m_level);
        level->m_levelString=rechecking?edited:setup;
        level->m_twoPlayerMode=owner->m_levelSettings->m_twoPlayerMode;
        Slots guard(scratch,nullptr);
        auto clone=new TrialEditor();
        copy=clone;
        guard.gm->m_levelEditorLayer=copy;
        guard.gm->m_gameLayer=copy;
        if(!clone->setupCopy(level)) {
            copy->release();copy=nullptr;
            return false;
        }
        if(!copy->m_levelSettings || copy->m_levelSettings->m_twoPlayerMode!=owner->m_levelSettings->m_twoPlayerMode ||
           !copy->m_editorUI || !copy->m_objects || copy->m_objects->count()!=stamp.size() ||
           !copy->m_player1 || !copy->m_player2 || copy->m_isPlatformer!=owner->m_isPlatformer || layout(copy)!=(rechecking?proposed:layout(owner))) return false;
        copy->m_startPosObject=nullptr;
        copy->m_isTestMode=true;
        auto index=instances(copy);
        if(live.empty()) {
            for(auto const& [key,o]:instances(owner)) {
                if(!o) {++skipped;continue;}
                if(!editable(o)) continue;
                auto it=index.find(key);
                if(locked(owner,o) || it==index.end() || !it->second || !editable(it->second)) {
                    ++skipped;continue;
                }
                retained.push_back(it->second);
                pool.push_back({o,it->second,1.e9f});
            }
        } else for(auto o:live) {
            auto it=index.find(rechecking?locations[objects.size()]:placement(o));
            if(it==index.end() || !it->second || !editable(it->second)) return false;
            retained.push_back(it->second);
            objects.push_back(it->second);
        }
        return true;
    }
    bool change(LevelEditorLayer* ed,std::vector<GameObject*> const& refs,Edit const& edit,bool reset,bool verifyOnly=false) {
        for(auto i:edit.ids) {
            float x=targets[i].x+(reset?0:edit.sign(i)*edit.dx),y=targets[i].y+(reset?0:edit.sign(i)*edit.dy);
            float scale=reset?1.f:1.f-edit.shrink*.01f;
            auto o=refs[i];
            float sx=targets[i].sx*scale,sy=targets[i].sy*scale;
            if(!verifyOnly) transform(ed,o,x,y,sx,sy);
            auto const& a=bounds[i];
            auto b=o->getObjectRect();
            float cx=a.origin.x+.5f*a.size.width+x-targets[i].x;
            float cy=a.origin.y+.5f*a.size.height+y-targets[i].y;
            if(!(b.size.width>0 && b.size.height>0 &&
                 std::abs(b.size.width-a.size.width*scale)<.02f &&
                 std::abs(b.size.height-a.size.height*scale)<.02f &&
                 std::abs(b.origin.x+.5f*b.size.width-cx)<.02f &&
                 std::abs(b.origin.y+.5f*b.size.height-cy)<.02f)) return false;
            if(std::abs(o->getPositionX()-x)>.001f || std::abs(o->getPositionY()-y)>.001f ||
               std::abs(o->m_customScaleX-sx)>.001f || std::abs(o->m_customScaleY-sy)>.001f)
                return false;
        }
        return true;
    }
    void begin(Result const& click,int goal) {
        owner=LevelEditorLayer::get();
        if(!owner || !owner->m_objects || !owner->m_level || busy() || !owner->m_editorUI || owner->m_playbackMode!=PlaybackMode::Not ||
           !owner->m_levelSettings)
            return fail("Stop playtesting before starting a search.");
        auto const& s=state();
        source=s.analyzed.inputs.empty()?s.last:s.analyzed;
        if(goal<2 || goal>16) return fail("Choose a target between 2 and 16 ticks.");
        if(!source.completed || s.temporary || source.end<=0 || source.inputs.empty() ||
           click.stale || !click.valid() || !click.down ||
           !std::is_sorted(source.inputs.begin(),source.inputs.end(),[](auto& a,auto& b){return a.time<b.time;}) ||
           std::any_of(source.inputs.begin(),source.inputs.end(),[&](auto& e){
               return !std::isfinite(e.time) || e.time<0 || e.time>source.end || e.button<1 || e.button>3;
           }))
            return fail("Analyze a completed run on this layout first.");
        auto it=std::find_if(source.inputs.begin(),source.inputs.end(),[&](auto const& e){
            return e.down && e.button==click.button && e.time==click.time && e.p1==click.p1;
        });
        if(it==source.inputs.end() || click.time>=source.end-1)
            return fail("This press is missing from the recorded route.");
        audit.keys=neighbors(source.inputs,size_t(it-source.inputs.begin()));
        audit.goal=goal;
        audit.start();
        setup=owner->getLevelString();
        stamp=identities(owner);
        if(setup.empty() || stamp.empty()) return fail("Empty editor snapshot.");
        sectionEnd=std::min(source.end,int(click.time)+180);
        // Long dash/flight holds can reach their limiting obstacle much later.
        for(auto q=it+1;q!=source.inputs.end();++q) {
            if(q->p1!=it->p1 || q->button!=it->button) continue;
            if(!q->down) sectionEnd=std::min(source.end,std::max(sectionEnd,int(q->time)+40));
            break;
        }
        running=true;
    }
    void discard(std::string why) {
        rejection=std::move(why);
        rechecking=false;
        winner.clear();
        rebuild=true;
        if(++candidate>=edits.size()) return fail(rejection);
        audit.start(true);
    }
    void consume(bool survived) {
        auto verdict=audit.accept(survived);
        if(verdict==Verdict::More) return;
        if(verdict==Verdict::Invalid) return fail("Original route failed or a skip already exists.");
        if(verdict==Verdict::Already) return fail("The original window already meets the goal.");
        if(rechecking) {
            if(verdict!=Verdict::Pass || expected!=audit.measured)
                return discard("Fresh copies disagreed. No verified alternative.");
            ready=true;running=false;return;
        }
        if(audit.baseline.empty()) audit.baseline=audit.measured;
        else if(verdict==Verdict::Pass) {
            if(!captureLayout()) return discard("Edit did not serialize cleanly.");
            expected=audit.measured;
            rechecking=rebuild=true;
            audit.start();
            return;
        }
        else {
            if(!change(copy,objects,edits[candidate],true)) {
                if(++candidate>=edits.size()) return fail("Could not restore candidate collision.");
                winner.clear();rebuild=true;audit.start(true);return;
            }
            ++candidate;
        }
        if(candidate>=edits.size()) return fail(rejection.empty()?"No edit met the window and route checks.":rejection);
        while(!change(copy,objects,edits[candidate],false)) {
            if(!change(copy,objects,edits[candidate],true)) return discard("Collision bounds did not reset.");
            if(++candidate>=edits.size()) return fail("No safe collision change found.");
        }
        winner.clear();
        audit.start(true);
    }
    void advance() {
        if(!running) return;
        if(owner!=LevelEditorLayer::get() || busy() || PlayLayer::get() || owner->m_playbackMode!=PlaybackMode::Not)
            return fail("The active editor changed. Search cancelled.");
        if(copy && Clock::now()-checked>std::chrono::milliseconds(500)) {
            if(!unchanged()) return fail("Level or macro changed. Search cancelled.");
            checked=Clock::now();
        }
        if(rebuild) dispose();
        if(!copy) {
            if(!unchanged()) return fail("Level or macro changed. Search again.");
            if(!createCopy()) {
                if(rechecking) return discard("Edited level changed after reloading.");
                return fail("Cannot reproduce this editor snapshot safely.");
            }
        }
        Slots guard(scratch,copy);
        if(rebuild) {
            rebuild=false;
            if(!change(copy,objects,edits[candidate],false,rechecking))
                return discard("Edited collision did not survive reload.");
        }
        auto start=Clock::now();
        do {
            auto test=audit.trial;
            bool route=test.kind==Kind::Route;
            bool skip=!route && test.kind!=Kind::Shift && test.kind!=Kind::Boundary;
            int end=source.end;
            // Let a skipped jump fail anywhere up to the end of the local section.
            if(skip) end=sectionEnd;
            if(!playing) {
                if(!build(source.inputs,scratch.queue,test,source.end)) {
                    if(skip || route) return fail("Invalid input sequence.");
                    consume(false);
                    continue;
                }
                scratch.nerfMatched=false;
                scratch.nerfFocus.reset();
                if(route) scratch.nerfFocus=source.inputs[test.index];
                ++attempts;
                scratch.resetting=true;
                startAttempt();
                copy->m_startPosObject=nullptr;
                copy->onPlaytest();
                scratch.resetting=false;
                if(copy->m_playbackMode!=PlaybackMode::Playing || copy->m_isPracticeMode)
                    return fail("Isolated playtest could not start from zero.");
                playing=true;diverged=false;compared=0;idle=0;
            }
            int before=scratch.tick;
            copy->update(1.f/60.f);
            if(before==scratch.tick && ++idle>64) return fail("Physics stopped in the isolated copy.");
            if(before!=scratch.tick) idle=0;
            bool dual=copy->m_gameState.m_isDualMode;
            auto a=copy->m_player1;
            auto b=copy->m_player2;
            if(!a || (dual && !b)) return fail("Missing player in isolated copy.");
            bool died=scratch.dead || a->m_isDead || (dual && b->m_isDead) ||
                copy->m_playbackMode!=PlaybackMode::Playing;
            if(route && !died && before!=scratch.tick) {
                Frame f{scratch.tick,dual,pose(a),dual?pose(b):Pose{}};
                if(audit.baseline.empty() && !audit.final) {
                    trace.push_back(f);
                    observe(f);
                }
                else if(compared>=trace.size()) diverged=true;
                else {
                    auto const& ref=trace[compared];
                    // Local movement can alter a landing. Preserve mode, gravity,
                    // dual participation and the route outside this section.
                    auto close=[](Pose const& a,Pose const& b) {
                        return (a.mask&~256)==(b.mask&~256) && a.size==b.size &&
                            std::abs(a.x-b.x)<=10 && std::abs(a.y-b.y)<=12;
                    };
                    bool local=f.tick>=source.inputs[test.index].time-24 && f.tick<sectionEnd;
                    if(audit.baseline.empty() || !local) diverged=f!=ref;
                    else diverged=f.tick!=ref.tick || f.dual!=ref.dual ||
                        !close(f.a,ref.a) || (f.dual && !close(f.b,ref.b));
                    if(!audit.baseline.empty()) {
                        if(!rechecking && !audit.final) winner.push_back(f);
                        else if(compared>=winner.size() || winner[compared]!=f) diverged=true;
                    }
                    ++compared;
                }
            }
            if(!died && !diverged && scratch.tick<end) continue;
            bool ok=!died && !diverged && scratch.tick>=end;
            if(!skip && ok && (scratch.next!=scratch.queue.size() ||
               !scratch.pending[0].empty() || !scratch.pending[1].empty())) {
                if(route && audit.baseline.empty()) return fail("Some inputs were never delivered.");
                ok=false;
            }
            if(ok && !skip && !route && !trace.empty()) {
                // A player stranded before a portal or on a platform may
                // survive the clock without reaching the recorded exit.
                auto const& last=trace.back();
                auto reached=[](Pose const& ref,PlayerObject* player) {
                    auto now=pose(player);
                    return (ref.mask&255)==(now.mask&255) && ref.size==now.size &&
                        std::abs(ref.x-now.x)<=30 && std::abs(ref.y-now.y)<=60;
                };
                ok=dual==last.dual && reached(last.a,a) && (!dual || reached(last.b,b));
            }
            if(route && ok && !scratch.nerfMatched) {
                if(audit.baseline.empty()) return fail("Recorded press does not match this layout.");
                ok=false;
            }
            if(route && ok && (audit.baseline.empty() || audit.final) && identities(owner)!=stamp)
                return fail("Layout changed. Search again.");
            if(route && ok && !audit.final && audit.baseline.empty()) {
                collect();
                if(edits.empty()) return fail(skipped?"No unique unlocked target near this input.":"No editable collision near this input.");
            }
            if(route) ok=ok &&
                ((!audit.final && audit.baseline.empty()) || compared==trace.size());
            stopTrial();
            if(!audit.baseline.empty() && !change(copy,objects,edits[candidate],false,true)) {
                if(++candidate>=edits.size()) return fail("Dynamic collision did not reset.");
                rechecking=false;winner.clear();rebuild=true;audit.start(true);return;
            }
            if(!audit.baseline.empty() && skip && ok && (size_t(audit.skip)>=audit.originalSkips.size() || !audit.originalSkips[audit.skip]))
                rejection="New skip detected. No verified alternative.";
            if(diverged && !audit.baseline.empty()) rejection="Route changed. No verified alternative.";
            consume(ok);
        } while(running && !rebuild && Clock::now()-start<std::chrono::milliseconds(10));
    }
    bool apply() {
        if(!ready || !unchanged()) {fail("Level or macro changed. Search again.");return false;}
        auto const& edit=edits[candidate];
        auto batch=CCArray::create();
        for(auto i:edit.ids) batch->addObject(live[i]);
        auto undo=UndoObject::createWithTransformObjects(batch,UndoCommand::Transform);
        if(!undo) {fail("Undo unavailable. No changes made.");return false;}
        if(!change(owner,live,edit,false) || layout(owner)!=proposed) {
            change(owner,live,edit,true);
            fail("Editor rejected the transform. Check the layout.");
            return false;
        }
        owner->addToUndoList(undo,false);
        owner->m_editorUI->updateButtons();
        ready=false;
        auto& s=state();
        double earliest=source.inputs[audit.keys.front()].time;
        for(auto k:audit.keys) earliest=std::min(earliest,source.inputs[k].time);
        for(auto& r:s.results) if(r.time>=earliest) r.stale=true;
        s.mapsOutdated=true;
        s.markersDirty=true;
        s.savedHash=0;
        s.cache={};
        s.checkpoints.clear();
        s.practice.clear();
        projClear();
        clearResume(owner->m_level);
        saveResults(owner->m_level);
        return true;
    }
};

class NerfPopup : public Popup {
    geode::Function<void()> refresh;
    Result click{};
    int goal=5;
    std::unique_ptr<SearchJob> job;
    CCLabelBMFont* target=nullptr;
    CCLabelBMFont* status=nullptr;
    CCLabelBMFont* detail=nullptr;
    CCMenuItemSpriteExtra *less=nullptr,*more=nullptr,*findButton=nullptr,*applyButton=nullptr;
    CCDrawNode* map=nullptr;
    CCLabelBMFont* text(std::string const& value,float y,float scale) {
        auto label=CCLabelBMFont::create(value.c_str(),"bigFont.fnt");
        label->setPosition({190.f,y});
        label->setAlignment(kCCTextAlignmentCenter);
        label->limitLabelWidth(350.f,scale,.15f);
        m_mainLayer->addChild(label);
        return label;
    }
    template<class Fn> CCMenuItemSpriteExtra* button(CCMenu* menu,char const* title,float x,float y,Fn fn) {
        auto sprite=ButtonSprite::create(title,"bigFont.fnt","GJ_button_01.png",.8f);
        sprite->setScale(.55f);
        auto item=CCMenuItemExt::createSpriteExtra(sprite,[fn](auto){fn();});
        item->setPosition({x,y});menu->addChild(item);
        return item;
    }
    void message(std::string const& line,std::string const& sub) {
        status->setString(line.c_str());status->limitLabelWidth(350.f,.37f,.15f);
        detail->setString(sub.c_str());detail->limitLabelWidth(350.f,.29f,.14f);
    }
    void setGoal(int delta) {
        goal=std::clamp(goal+delta,2,16);
        target->setString(fmt::format("{} consecutive ticks",goal).c_str());
    }
    void controls(bool enabled) {
        for(auto button:{less,more,findButton}) button->setVisible(enabled);
    }
    void preview() {
        auto& j=*job;
        auto const& edit=j.edits[j.candidate];
        auto const& first=j.targets[edit.ids.front()];
        auto const& last=j.targets[edit.ids.back()];
        std::string change=edit.shrink?fmt::format("Scale {}%",100-edit.shrink):
            fmt::format("{}X {:+}   Y {:+}",edit.split?"Opposite  ":"",edit.dx,edit.dy);
        message(fmt::format("{} to {} ticks    {}",j.audit.baseline.front().width(),
            j.audit.measured.front().width(),change),
            fmt::format("{} object(s)   ID {} at {:.1f}, {:.1f}    Gray = old    Green = new\n{} neighbor checks    {} skip tests    Both route passes matched",
            edit.ids.size(),first.type,first.x,first.y,j.audit.keys.size()-1,j.audit.checks()));
        map->clear();
        for(bool proposed:{false,true}) for(auto i:edit.ids) {
            auto const& r=j.bounds[i];
            float zoom=std::min({1.6f,290.f/(std::abs(last.x-first.x)+r.size.width+18.f),
                70.f/(std::abs(last.y-first.y)+r.size.height+18.f)});
            for(auto k:edit.ids) zoom=std::min(zoom,std::min(290.f/(std::abs(last.x-first.x)+j.bounds[k].size.width+18.f),
                70.f/(std::abs(last.y-first.y)+j.bounds[k].size.height+18.f)));
            float x=190.f+zoom*(r.origin.x+.5f*r.size.width-(first.x+last.x)*.5f+(proposed?edit.sign(i)*edit.dx:0));
            float y=109.f+zoom*(r.origin.y+.5f*r.size.height-(first.y+last.y)*.5f+(proposed?edit.sign(i)*edit.dy:0));
            float h=zoom*.5f*(proposed?1.f-.01f*edit.shrink:1.f);
            float w=r.size.width*h;h*=r.size.height;
            CCPoint p[]={{x-w,y-h},{x-w,y+h},{x+w,y+h},{x+w,y-h}};
            for(int k=0;k<4;++k) map->drawSegment(p[k],p[(k+1)%4],proposed?.8f:1.5f,
                proposed?ccColor4F{.45f,1.f,.55f,1.f}:ccColor4F{.7f,.7f,.7f,1.f});
        }
        applyButton->setVisible(true);
    }
    void beginSearch() {
        controls(false);
        job=std::make_unique<SearchJob>();
        job->begin(click,goal);
        schedule(schedule_selector(NerfPopup::pump));
    }
    void pump(float) {
        job->advance();
        if(job->running) {
            message(job->audit.baseline.empty()?"Measuring original windows":
                fmt::format("Candidate {} / {}",job->candidate+1,job->edits.size()),
                fmt::format("{} trials from zero   -   Close to cancel",job->attempts));
            return;
        }
        unschedule(schedule_selector(NerfPopup::pump));
        job->dispose();
        if(job->ready && job->unchanged()) return preview();
        message(job->ready?"Layout changed. Search again.":job->reason,"No changes applied.");
        controls(true);
    }
    bool init(Result const& r) {
        if(!Popup::init(380.f,258.f,"GJ_square01.png")) return false;
        click=r;setTitle("Smart Nerf");
        auto menu=CCMenu::create();menu->setPosition({0,0});m_mainLayer->addChild(menu,2);
        text(fmt::format("{} {} at tick {:.2f}",r.p1?"P1":"P2",r.button==2?"left":r.button==3?"right":"jump",r.time),210,.34f);
        target=text("5 consecutive ticks",184,.4f);
        less=button(menu,"-",65,184,[this]{setGoal(-1);});
        more=button(menu,"+",315,184,[this]{setGoal(1);});
        status=text("Move 1 to 8 units   -   Check both players",155,.36f);
        detail=text("Checks both neighbors and the recorded route.\nNothing moves until you press Apply.",54,.29f);
        map=CCDrawNode::create();m_mainLayer->addChild(map);
        findButton=button(menu,"Find change",190,108,[this]{beginSearch();});
        applyButton=button(menu,"Apply",190,21,[this]{
            if(job && job->apply()) {
                refresh();
                Notification::create("Applied. Use editor Undo to revert.",NotificationIcon::Info)->show();
                onClose(nullptr);
            } else {
                applyButton->setVisible(false);map->clear();controls(true);
                message(job->reason,"Run a new search.");
            }
        });
        applyButton->setVisible(false);
        return true;
    }
public:
    void onExit() override {
        unschedule(schedule_selector(NerfPopup::pump));
        job.reset();
        Popup::onExit();
    }
    static void open(Result const& click,geode::Function<void()> refresh) {
        auto popup=new NerfPopup();
        popup->refresh=std::move(refresh);
        if(popup->init(click)) {popup->autorelease();popup->show();}
        else delete popup;
    }
};
}
void openSmartNerf(Result const& click,geode::Function<void()> refresh) {
    if(!busy() && inEditor()) NerfPopup::open(click,std::move(refresh));
}
}
