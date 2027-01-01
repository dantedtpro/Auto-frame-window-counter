"""Exercise the production editor job against a deterministic fake playtest, without GD."""
import subprocess, tempfile
from pathlib import Path
src = Path('src/SmartNerf.cpp').read_text()
session = Path('src/Session.hpp').read_text()
code = r'''
#include <bits/stdc++.h>
#include "SmartNerf.hpp"
#include "Framegaps.hpp"
#include "Coach.hpp"
namespace afw {
''' + session[session.index('struct Input'):session.index('// Geode 6')] + r'''
enum class Mode {Record,Analyze};
struct State {
    Run analyzed,last; Mode mode=Mode::Record;
    int phase=0,tick=0,savedHash=0,cache=0;
    size_t next=0;
    bool dead=false,resetting=false,markersDirty=false,temporary=false,mapsOutdated=false;
    std::optional<Input> nerfFocus;bool nerfMatched=false;
    std::vector<Input> queue,pending[2],checkpoints,practice;
    std::vector<Result> results;
};
State original,*nerfSandbox=nullptr;
State& state(){return nerfSandbox?*nerfSandbox:original;}
bool busy(){return state().mode!=Mode::Record;}
void startAttempt(){state().tick=0;state().next=0;state().dead=false;}
void projClear(){}
void clearResume(void*){}
void saveResults(void*){}
}
struct FMODAudioEngine {
    static FMODAudioEngine* sharedEngine(){static FMODAudioEngine v;return &v;}
    float music=.35f,sfx=.45f;
    float getBackgroundMusicVolume(){return music;}float getEffectsVolume(){return sfx;}
    void setBackgroundMusicVolume(float v){music=v;}void setEffectsVolume(float v){sfx=v;}
};
template<class T> using Ref=T*;
struct CCPoint{float x,y;};
struct CCRect{CCPoint origin;struct {float width,height;} size;};
enum class GameObjectType {Hazard,AnimatedHazard,TeleportPortal,TeleportOrb,Decoration,Slope};
struct GameObject {
    int m_objectID=8,m_uniqueID=100,m_groupCount=0,m_linkedGroup=0,m_editorLayer=0,m_editorLayer2=0;
    bool m_hasGroupParent=false,m_hasAreaParent=false,m_hasGroupParentsString=false,
        m_isInvisible=false,m_isHighDetail=false,m_isNoTouch=false,m_isOrientedBoxDirty=false,
        m_isTrigger=false,m_isSpawnOrderTrigger=false;
    GameObjectType m_objectType=GameObjectType::Hazard;
    float x=160,y=15,m_customScaleX=1,m_customScaleY=1;
    bool isFlipY(){return false;}bool isFlipX(){return false;}
    float angle=0;float getRotationX(){return angle;} float getRotationY(){return 0;}
    float getPositionX(){return x;}float getPositionY(){return y;}
    void updateCustomScaleX(float v){m_customScaleX=v;}
    void updateCustomScaleY(float v){m_customScaleY=v;}
    void updateStartValues(){}void setObjectRectDirty(bool){}
    CCRect getObjectRect(){float h=m_customScaleX*5;return {{x-h,y-h},{2*h,2*h}};}
};
struct PlayerObject:GameObject{
    float m_vehicleSize=1;double m_yVelocity=0;
    bool m_isShip=false,m_isDart=false,m_isSwing=false,m_isUpsideDown=false,m_isRobot=false,
        m_isSpider=false,m_isBird=false,m_isBall=false,m_isOnGround=true,m_isDead=false,m_isDashing=false,m_wasTeleported=false;
};
struct CCArray:std::vector<GameObject*> {
    static CCArray* create(){static CCArray arr;arr.clear();return &arr;}
    void addObject(GameObject* o){push_back(o);}size_t count(){return size();}
};
template<class T> CCArray& CCArrayExt(CCArray* a){return *a;}
enum class UndoCommand {Transform};
struct UndoObject {
    static UndoObject* createWithTransformObjects(CCArray* a,UndoCommand){
        assert(a->count()==1);static UndoObject obj;return &obj;
    }
};
struct GJGameLevel{
    std::string m_levelString="A";bool m_twoPlayerMode=false;
    void copyLevelInfo(GJGameLevel* p){*this=*p;}
    static GJGameLevel* create(){static GJGameLevel v;return &v;}
};
struct EditorUI {
    void moveObject(GameObject* o,CCPoint p){o->x+=p.x;o->y+=p.y;}
    void updateButtons(){}
};
struct PlayLayer {static PlayLayer* get(){return nullptr;}};
struct GJBaseGameLayer {};
struct LevelEditorLayer;
struct GameManager {
    GJBaseGameLayer* m_gameLayer=nullptr;LevelEditorLayer* m_levelEditorLayer=nullptr;
    static GameManager* get(){static GameManager g;return &g;}
};
enum class PlaybackMode{Not,Playing};
int copies=0;
bool drift=false; GameObject model; bool platform=false;
struct LevelEditorLayer:GJBaseGameLayer {
    virtual ~LevelEditorLayer()=default;
    static LevelEditorLayer* get(){return GameManager::get()->m_levelEditorLayer;}
    GameObject spike,controller;float initial=0;
    CCArray arr,*m_objects=&arr;
    GJGameLevel level,*m_level=&level,*m_levelSettings=&level;
    EditorUI ui,*m_editorUI=&ui;
    PlayerObject a,b,*m_player1=&a,*m_player2=&b;
    struct {bool m_isDualMode=true;} m_gameState;
    PlaybackMode m_playbackMode=PlaybackMode::Not;
    bool m_isPlatformer=false,m_isTestMode=false,m_isPracticeMode=false;
    void* m_startPosObject=nullptr;
    int undos=0;
    LevelEditorLayer(){
        controller.m_objectID=901;controller.m_isTrigger=true;
        arr.push_back(&spike);arr.push_back(&controller);
    }
    bool init(GJGameLevel* l,bool){++copies;level=*l;spike=model;if(level.m_levelString.ends_with("*"))spike.y=14;m_isPlatformer=platform;return true;}
    bool isLayerLocked(int){return false;}
    void addToUndoList(UndoObject*,bool){++undos;}
    void updateObjectSection(GameObject*){}
    std::string getLevelString(){return level.m_levelString+(spike.y==14?"*":"");}
    void cleanup(){}void release(){delete this;}
    void onPlaytest(){initial=spike.x;m_playbackMode=PlaybackMode::Playing;}
    void onStopPlaytest(){spike.x=initial;m_playbackMode=PlaybackMode::Not;}
    void update(float) {
        assert(this==get() && afw::nerfSandbox);
        auto& s=afw::state();
        s.tick+=4;s.next=s.queue.size();if(s.nerfFocus && s.tick==100)s.nerfMatched=true;
        a.x=b.x=float(s.tick);
        if(initial>900 && s.tick>=96) spike.x=initial-840;
        if(drift && copies==2)b.x+=1;
        if(s.tick>=120) s.dead=std::none_of(s.queue.begin(),s.queue.end(),[&](auto e){
            return e.down && std::abs(e.time-100)<=(spike.y==14?2:1);
        });
    }
};
''' + src[src.index('namespace afw {'):src.index('class NerfPopup')] + r'''
}}
int main(){
    using namespace afw;
    LevelEditorLayer owner;
    auto gm=GameManager::get();gm->m_gameLayer=gm->m_levelEditorLayer=&owner;
    original.last={{{100,1,true,true,100,15},{108,1,true,false}},200,true};
    Result click{100,1,true,true,3,""};click.x=100;click.y=15;
    original.results={click};
    auto search=[&](SearchJob& j){
        copies=0;model=owner.spike;platform=owner.m_isPlatformer;
        j.begin(click,5);
        for(int i=0;i<500 && j.running;i++){
            j.advance();
            assert(FMODAudioEngine::sharedEngine()->music==.35f && FMODAudioEngine::sharedEngine()->sfx==.45f);
            assert(!nerfSandbox && owner.spike.y==15 && gm->m_gameLayer==&owner);
        }
        j.dispose();assert(!j.running && LevelEditorLayer::get()==&owner);
    };
    SearchJob grouped;owner.spike.m_groupCount=1;search(grouped);
    assert(grouped.ready && copies==2);owner.spike.m_groupCount=0;
    for(auto type:{GameObjectType::Slope,GameObjectType::TeleportPortal,GameObjectType::TeleportOrb,GameObjectType::AnimatedHazard}) {
        SearchJob alternate;
        owner.spike.m_objectType=type;
        owner.spike.m_objectID=77;
        owner.spike.m_customScaleX=1.5f;
        owner.m_isPlatformer=true;
        search(alternate);
        assert(alternate.ready && alternate.targets.front().sx==1.5f);
    }
    owner.spike=GameObject{};owner.m_isPlatformer=false;
    SearchJob moving;
    owner.spike.x=1000;
    owner.spike.angle=25;
    owner.spike.m_groupCount=1;
    search(moving);
    assert(moving.ready && moving.live.size()==1 && moving.live.front()==&owner.spike);
    owner.spike=GameObject{};
    SearchJob mismatch;drift=true;search(mismatch);
    assert(!mismatch.ready && copies>=2);drift=false;
    SearchJob stale;search(stale);assert(stale.ready);
    owner.level.m_levelString="B";
    assert(!stale.apply() && !owner.undos && owner.spike.y==15);
    SearchJob partial;search(partial);assert(partial.ready);
    original.last.completed=false;
    assert(!partial.apply() && !owner.undos && owner.spike.y==15);
    original.last.completed=true;
    SearchJob valid;search(valid);
    assert(valid.ready && copies==2 && valid.audit.measured[0].width()==5);
    assert(valid.apply() && owner.undos==1 && owner.spike.y==14);
    assert(original.mapsOutdated && original.results[0].stale && !valid.apply());
}
'''
with tempfile.TemporaryDirectory() as folder:
    out = Path(folder)/'nerf'
    subprocess.run(['g++','-std=c++23','-D_GLIBCXX_ASSERTIONS','-Isrc','-x','c++','-','-o',out],input=code,text=True,check=True)
    subprocess.run([out],check=True)
