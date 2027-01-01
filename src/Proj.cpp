#include <cstdlib>
#include <chrono>
#include "Session.hpp"
#include "History.hpp"
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <cstring>

using namespace geode::prelude;

// Proyecciones: por donde pasaron las pruebas que sobrevivieron, dibujado sobre un layout propio.
namespace afw {

void projClear() {
    auto& s = state();
    s.gapReferenceSafe = false;
    s.gapBaseline.clear();
    s.gapTail={};
    s.gapKey=s.gapGeneration=0;
    s.gapMap.clear();
    s.gapSpans.clear();
    s.gapTrial.clear();
    s.gapTrail.clear();
    s.proj.clear(); s.samples.clear(); s.trial.clear(); s.refPos.clear(); s.refHalf.clear(); s.refLift.clear();
}

// en ship la linea sale del cubo que va arriba de la nave
static float lift(PlayerObject* p) {
    return p->m_isShip ? (p->m_isUpsideDown ? -5.f : 5.f) * p->m_vehicleSize : 0.f;
}

static gaps::Box boxOf(PlayerObject* player) {
    auto r = player->getObjectRect();
    return {r.origin.x, r.origin.y, r.size.width, r.size.height};
}

// una vez por frame de fisica: solo anota posiciones
void projTick(GJBaseGameLayer* layer) {
    auto& s = state();
    if (!layer->m_player1) return;
    if (s.mode==Mode::Analyze) {
        if (s.dead) return;
        if (s.phase!=5 && !s.alignReference) {
            if (s.phase!=0 && s.phase!=7 && s.phase!=1 && s.phase!=10 &&
                !(s.phase==2 && s.centeredRoute)) return;
            if (s.quick || s.temporary || fastChecking()) return;
            if (s.phase==7 && s.tick<s.probes[s.probeAt].press) return;
        }
    }
    auto pos = layer->m_player1->getPosition();
    size_t t = static_cast<size_t>(s.tick);
    if (s.mode == Mode::Play && s.framegaps) {
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        for (int i = 0; i < (dual ? 2 : 1); ++i) {
            auto b = boxOf(i ? layer->m_player2 : layer->m_player1);
            s.gapTrail.push_back({b,s.tick,i,(i?layer->m_player2:layer->m_player1)->m_wasTeleported});
        }
        return;
    }
    if (s.mode == Mode::Record) s.mine[t % s.mine.size()] = pos.y;
    else if (s.mode != Mode::Analyze || s.dead) return;
    else if (s.phase == 5 || s.alignReference) {
        if (s.refPos.size() <= t) s.refPos.resize(t + 1, CCPoint{-1.f, 0.f});
        s.refPos[t] = pos;
        if (s.refHalf.size() <= t) s.refHalf.resize(t + 1, 15.f);
        auto box=boxOf(layer->m_player1);
        s.refHalf[t] = box.h / 2;
        if (s.refLift.size() <= t) s.refLift.resize(t + 1, 0.f);
        s.refLift[t] = lift(layer->m_player1);
        if (s.temporary) return;
        if(s.gapBaseline.size()<=t) s.gapBaseline.resize(t+1);
        s.gapBaseline[t]={box,s.tick,0,layer->m_player1->m_wasTeleported};
        s.gapTrial.push_back(s.gapBaseline[t]);
        if (layer->m_gameState.m_isDualMode && layer->m_player2)
            s.gapTrial.push_back({boxOf(layer->m_player2),s.tick,1,layer->m_player2->m_wasTeleported});
    } else {
        if (t < s.refPos.size() && std::abs(pos.y - s.refPos[t].y) >= .5f)
            s.trial.push_back({s.tick, pos.y});
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        auto box=boxOf(layer->m_player1);
        gaps::Sample now{box,s.tick,0,layer->m_player1->m_wasTeleported};
        // Deduplicate whole segments, never just one end. A branch that
        // rejoins at a pad still has a distinct approach to that hitbox.
        auto prev=s.gapTail;
        bool adjacent=prev.tick+1==s.tick && prev.box.w>0;
        auto matches=[&](gaps::Sample const& sample) {
            return s.gapReferenceSafe && std::size_t(sample.tick)<s.gapBaseline.size()
                && s.gapBaseline[sample.tick]==sample;
        };
        if(dual || !matches(now) || (adjacent && !matches(prev))) {
            if(adjacent && (s.gapTrial.empty() || s.gapTrial.back().tick!=prev.tick))
                s.gapTrial.push_back(prev);
            s.gapTrial.push_back(now);
        }
        s.gapTail=now;
        if (dual) s.gapTrial.push_back({boxOf(layer->m_player2),s.tick,1,layer->m_player2->m_wasTeleported});
    }
}

void projEnd(bool survived) {
    auto& s = state();
    if (s.phase == 5) s.gapReferenceSafe = survived;
    gaps::Sample prev[2]{};
    for (auto sample : s.gapTrial) {
        s.gapMap.sweep(prev[sample.player],sample,survived);
        prev[sample.player]=sample;
    }
    s.gapTrial.clear();
    if (survived) for (auto const& [t, y] : s.trial) {
        if (t >= static_cast<int>(s.refPos.size()) || std::abs(y - s.refPos[t].y) < 0.5f) continue;
        if (s.samples.size() <= static_cast<size_t>(t)) s.samples.resize(t + 1, {1e30f, -1e30f});
        auto& range = s.samples[t];
        range.low = std::min(range.low, y);
        range.high = std::max(range.high, y);
    }
    s.trial.clear();
}

static std::filesystem::path projPath(GJGameLevel* level) {
    return saveDir() / fmt::format("proj5-{}-{}.bin", level->m_levelID.value(), gaps::nameKey(std::string(level->m_levelName)));
}

// Keep older map generations addressable when a different profile is saved.
static std::filesystem::path archiveMap(uint64_t generation) {
    return saveDir()/"analysis-maps"/(std::to_string(generation)+".bin");
}
static bool archivePair(GJGameLevel* level,uint64_t generation) {
    if(!generation) return true;
    namespace fs=std::filesystem;
    std::error_code ec;
    auto dest=archiveMap(generation);
    fs::create_directories(dest.parent_path(),ec);
    if(ec) return false;
    for(auto ext:{".bin",".gaps"}) {
        dest.replace_extension(ext);
        if(fs::exists(dest,ec)) continue;
        if(!fs::copy_file(projPath(level).replace_extension(ext),dest,fs::copy_options::none,ec)) return false;
    }
    return true;
}

// A standalone map belongs to the exact level revision and source timeline.
// Keep the prefix separate from the analyses list and the current report.
static std::string soloPrefix(GJGameLevel* level,uint64_t source) {
    auto const& bytes=level->m_levelString;
    return fmt::format("solo-{}-{}-{}-{}-",level->m_levelID.value(),
        gaps::nameKey(std::string_view(bytes.data(),bytes.size())),int(level->m_twoPlayerMode),source);
}

// Keep the two legacy percentile slots for binary compatibility.
void projBuild(GJGameLevel* level) {
    auto& s = state();
    if (s.refPos.empty() || s.temporary || s.quick) return;
    s.mapsOutdated=false;
    s.proj.assign(s.refPos.size(), {});
    for (size_t t = 0; t < s.refPos.size(); ++t) {
        if (s.refPos[t].x < 0) continue;
        float low = s.refPos[t].y, high = low;
        if (t < s.samples.size()) {
            low = std::min(low, s.samples[t].low);
            high = std::max(high, s.samples[t].high);
        }
        s.proj[t] = {s.refPos[t].x, low, low, high, high, t < s.refHalf.size() ? s.refHalf[t] : 15.f,
            t < s.refLift.size() ? s.refLift[t] : 0.f};
    }
    s.gapSpans = s.gapMap.finish();
    if(s.mapOnly && s.gapSpans.empty()) return;
    ByteVector bytes(s.proj.size() * sizeof(State::Slice));
    std::memcpy(bytes.data(), s.proj.data(), bytes.size());
    // Bind the sidecar to both the exact projection bytes and the saved report.
    s.gapKey=gaps::identity(s.macro);
    s.gapGeneration=static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
    std::error_code ec;
    // A repeated system-clock timestamp must never alias an older map.
    for(int attempt=0;attempt<128;++attempt) {
        auto file=archiveMap(s.gapGeneration);
        if(!std::filesystem::exists(file,ec) && !ec &&
           !std::filesystem::exists(file.replace_extension(".gaps"),ec) && !ec)break;
        if(ec || attempt==127) {
            s.gapGeneration=0;
            Notification::create("Cannot reserve a new map file",NotificationIcon::Error)->show();
            return;
        }
        ++s.gapGeneration;
    }
    auto base=s.mapOnly?archiveMap(s.gapGeneration):projPath(level);
    if(s.mapOnly) std::filesystem::create_directories(base.parent_path(),ec);
    bool written=!ec && utils::file::writeBinary(utf(base),bytes).isOk();
    auto keyStart=bytes.size();
    auto offset = keyStart+sizeof(s.gapKey)+sizeof(s.gapGeneration);
    bytes.resize(offset);
    std::memcpy(bytes.data()+keyStart,&s.gapKey,sizeof(s.gapKey));
    std::memcpy(bytes.data()+keyStart+sizeof(s.gapKey),&s.gapGeneration,sizeof(s.gapGeneration));
    bytes.resize(offset + s.gapSpans.size() * sizeof(gaps::Span));
    if (!s.gapSpans.empty())
        std::memcpy(bytes.data() + offset, s.gapSpans.data(), bytes.size() - offset);
    if(!written || !utils::file::writeBinary(utf(base.replace_extension(".gaps")),bytes).isOk() ||
       (!s.mapOnly && !archivePair(level,s.gapGeneration))) {
        Notification::create("Frame Gaps could not be archived",NotificationIcon::Error)->show();
        return;
    }
    if(s.mapOnly) {
        auto file=base.parent_path()/(soloPrefix(level,s.buildingSource)+std::to_string(s.gapGeneration)+".json");
        if(!history::publish(file,runJson(s.macro).dump(matjson::NO_INDENTATION)))
            Notification::create("Map available in this session only",NotificationIcon::Error)->show();
    }
}

void projLoad(GJGameLevel* level,uint64_t generation) {
    projClear();
    if(state().mapsOutdated) return;
    auto path=projPath(level);
    std::error_code ec;
    bool archived=generation && std::filesystem::exists(archiveMap(generation),ec) &&
        std::filesystem::exists(archiveMap(generation).replace_extension(".gaps"),ec);
    if(archived) path=archiveMap(generation);
    auto res = utils::file::readBinary(utf(path));
    if (!res) return;
    auto bytes = res.unwrap();
    if (bytes.empty() || bytes.size() % sizeof(State::Slice)) return;
    auto extra = utils::file::readBinary(utf(path.replace_extension(".gaps")));
    if (extra) {
        auto data = extra.unwrap();
        auto offset=bytes.size()+sizeof(state().gapKey)+sizeof(state().gapGeneration);
        if (data.size() >= offset && (data.size() - offset) % sizeof(gaps::Span) == 0 &&
            std::memcmp(data.data(), bytes.data(), bytes.size()) == 0) {
            std::memcpy(&state().gapKey,data.data()+bytes.size(),sizeof(state().gapKey));
            std::memcpy(&state().gapGeneration,data.data()+bytes.size()+sizeof(state().gapKey),sizeof(state().gapGeneration));
            state().gapSpans.resize((data.size() - offset) / sizeof(gaps::Span));
            if(data.size()>offset) std::memcpy(state().gapSpans.data(), data.data() + offset, data.size() - offset);
        }
    }
    auto& spans=state().gapSpans;
    if((generation && state().gapGeneration!=generation) ||
       std::any_of(spans.begin(),spans.end(),[](gaps::Span const& r){
        return !gaps::validSpan(r);
    }) || !state().gapGeneration || !state().gapKey) { projClear(); return; }
    state().proj.resize(bytes.size() / sizeof(State::Slice));
    std::memcpy(state().proj.data(), bytes.data(), state().proj.size() * sizeof(State::Slice));
    for(auto const& r:state().proj) {
        if(!std::isfinite(r.x) || !std::isfinite(r.min) || !std::isfinite(r.max) ||
           !std::isfinite(r.lift) || !std::isfinite(r.half) || r.min>r.max || r.half<=0) {
            projClear();return;
        }
    }
    if(!archived && state().gapGeneration) (void)archivePair(level,state().gapGeneration);
}

// si saliste del camino seguro: cuanto antes de morir y hacia donde (sirve sin importar tu patron de clicks)
std::string corridorReport() {
    auto& s = state();
    if(s.mapsOutdated || s.proj.empty() || !s.gapKey ||
       s.gapKey!=gaps::identity(s.analyzed.inputs.empty()?s.last:s.analyzed)) return "";
    int out = -1;
    bool high = false;
    for (int t = s.tick; t > std::max(0, s.tick - static_cast<int>(s.mine.size()) + 1); --t) {
        if (t >= static_cast<int>(s.proj.size()) || s.proj[t].x <= 0) continue;
        float y = s.mine[t % s.mine.size()];
        bool above = y > s.proj[t].max + 4, below = y < s.proj[t].min - 4;
        if (above || below) { out = t; high = above; }
        else if (out >= 0) break;
    }
    if (out < 0) return "";
    return fmt::format("Died: went too {} {:.2f}s before dying", high ? "high" : "low", (s.tick - out) / 240.0);
}

namespace {
// relleno continuo (sin las rayas que dejan los poligonos sueltos)
class Strip : public CCNode {
public:
    std::vector<ccVertex2F> points;
    std::vector<ccColor4F> colors;
    ccColor4F color;
    static Strip* create(ccColor4F color) {
        auto ret = new Strip();
        ret->init();
        ret->color = color;
        ret->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
        ret->autorelease();
        return ret;
    }
    void add(float x, float low, float high) {
        points.push_back({x, low});
        points.push_back({x, high});
    }
    void draw() override {
        if (points.size() < 4) return;
        CC_NODE_DRAW_SETUP();
        ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position | kCCVertexAttribFlag_Color);
        ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (colors.size() < points.size()) colors.resize(points.size(), color);
        glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, points.data());
        glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_FLOAT, GL_FALSE, 0, colors.data());
        glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(points.size()));
    }
};

// Separate batches keep the cost of drawing long levels bounded by the visible area.
gaps::Box current[2];
int playerCount = 0;
class Tiles : public Strip {
public:
    std::vector<gaps::Band> history;
    gaps::Map trailMap;
    int samples=0;
    bool dirty=false;
    float left = 1e9f, right = -1e9f;
    static Tiles* make(CCNode* parent, int z, ccColor4F tint) {
        auto node = new Tiles();
        node->init();
        node->color = tint;
        node->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
        node->autorelease();
        parent->addChild(node, z);
        return node;
    }
    void quad(float x, float x2, float lo, float hi, float lo2, float hi2,
              float lowAlpha = 1.f, float highAlpha = 1.f) {
        left = std::min({left, x, x2});
        right = std::max({right, x, x2});
        bool gradient = lowAlpha != 1.f || highAlpha != 1.f;
        if (!points.empty()) {
            auto last = points.back();
            points.push_back(last);
            points.push_back({x, lo});
        }
        auto start = points.size();
        add(x, lo, hi);
        add(x2, lo2, hi2);
        if (gradient) {
            colors.resize(points.size(), color);
            colors[start].a = colors[start+2].a = color.a * lowAlpha;
            colors[start+1].a = colors[start+3].a = color.a * highAlpha;
        }
    }
    void rect(float x, float y, float w, float h) {
        quad(x, x+w, y, y+h, y, y+h);
    }
    void band(float x,float x2,gaps::Range l,gaps::Range r) {
        float a=std::min(.55f,(l.high-l.low)*.5f);
        float b=std::min(.55f,(r.high-r.low)*.5f);
        quad(x,x2,l.low,l.low+a,r.low,r.low+b,0,1);
        quad(x,x2,l.low+a,l.high-a,r.low+b,r.high-b);
        quad(x,x2,l.high-a,l.high,r.high-b,r.high,1,0);
    }
    void rim(float x, float x2, float y, float y2, float radius) {
        float feather = .55f;
        quad(x,x2,y-radius-feather,y-radius,y2-radius-feather,y2-radius,0,1);
        quad(x,x2,y-radius,y+radius,y2-radius,y2+radius);
        quad(x,x2,y+radius,y+radius+feather,y2+radius,y2+radius+feather,1,0);
    }
    void draw() override {
        if (dirty) {
            history.clear();
            std::vector<gaps::Span> spans;
            for (auto const& [base,row]:trailMap.columns)
                for(int i=0;i<gaps::Map::page;++i) row[i].emit(base+i,spans);
            gaps::contours(spans,[&](auto a,auto l,auto r) {
                left=std::min(left,float(a.x));
                right=std::max(right,float(a.x+1));
                history.push_back({float(a.x),float(a.x+1),l,r});
            });
            dirty=false;
            if(samples>=160) trailMap.columns.clear();
        }
        if (points.empty() && history.empty()) return;
        auto win = CCDirector::get()->getWinSize();
        float a = convertToNodeSpace({0, 0}).x;
        float b = convertToNodeSpace({win.width, 0}).x;
        float c = convertToNodeSpace({0, win.height}).x;
        float d = convertToNodeSpace({win.width, win.height}).x;
        if (right < std::min({a,b,c,d}) || left > std::max({a,b,c,d})) return;
        if (!history.empty()) {
            points.clear();
            colors.clear();
            for (auto strip : history)
                gaps::clip(strip,current,playerCount,[&](gaps::Band r){band(r.x,r.end,r.l,r.r);});
        }
        Strip::draw();
    }
};

Tiles* trails[2]{};
void buildGaps(CCNode* root) {
    auto& s = state();
    auto red = Tiles::make(root, 0, {.95f, .09f, .10f, .41f});
    red->rect(-10000000.f, -10000000.f, 20000000.f, 20000000.f);
    struct Batch { Tiles *safe, *edge, *failed; };
    std::unordered_map<int, Batch> chunks[2];
    gaps::contours(s.gapSpans, [&](gaps::Span const& a, gaps::Range l, gaps::Range r) {
        bool second=(a.safe & 2)!=0;
        auto& batch = chunks[second][a.x / 512];
        float x = static_cast<float>(a.x);
        if (a.safe & 1) {
            if (!batch.safe) {
                batch.safe = Tiles::make(root, 2, {.38f, .92f, .55f, .82f});
                batch.edge = Tiles::make(root, 3, second ? ccColor4F{.55f,1.f,.96f,.95f} : ccColor4F{.67f,1.f,.72f,.95f});
            }
            batch.safe->band(x,x+1,l,r);
            float w = std::min({.95f, (l.high-l.low)*.22f, (r.high-r.low)*.22f});
            batch.edge->rim(x,x+1,l.low+w,r.low+w,w);
            batch.edge->rim(x,x+1,l.high-w,r.high-w,w);
        } else {
            if (!batch.failed) batch.failed = Tiles::make(root, 1, {1.f, .61f, .39f, .64f});
            batch.failed->band(x,x+1,l,r);
        }
    });
    // Render the last fraction separately. Never commit a render pose
    // to the physics trail, even at low FPS or while the camera rolls.
    Tiles::make(root,5,{.13f,.65f,.95f,1.f})->setID("tip1");
    Tiles::make(root,5,{.18f,.81f,1.f,1.f})->setID("tip2");
    auto front = CCDrawNode::create();
    front->setID("front");
    root->addChild(front, 6);
}

void drawGaps(GJBaseGameLayer* layer, CCNode* view) {
    auto& s = state();
    auto front = static_cast<CCDrawNode*>(view->getChildByID("front"));
    front->clear();
    current[0] = boxOf(layer->m_player1);
    playerCount = 1;
    if (layer->m_gameState.m_isDualMode && layer->m_player2)
        current[playerCount++] = boxOf(layer->m_player2);
    for (auto sample:s.gapTrail) {
        auto& prev=s.lastPlayed[sample.player];
        auto& played=trails[sample.player];
        if (!played || played->samples>=160 || sample.teleport || sample.tick!=prev.tick+1) {
            played=Tiles::make(view,4,sample.player ? ccColor4F{.18f,.81f,1.f,1.f} : ccColor4F{.13f,.65f,.95f,1.f});
            if(!sample.teleport && sample.tick==prev.tick+1) played->trailMap.add(prev.box,true);
        }
        ++played->samples;
        played->dirty=true;
        played->trailMap.sweep(prev,sample,true);
        prev=sample;
    }
    s.gapTrail.clear();
    for (int n = 0; n < 2; ++n) {
        auto tip=static_cast<Tiles*>(view->getChildByID(n?"tip2":"tip1"));
        tip->points.clear();
        tip->colors.clear();
        if(n>=playerCount) continue;
        auto r = current[n];
        auto prev=s.lastPlayed[n];
        auto player=n?layer->m_player2:layer->m_player1;
        if(prev.tick==s.tick && prev.box.w>0 && prev.box!=r && !player->m_wasTeleported) {
            gaps::Sample live{r,s.tick+1,n,false};
            if(gaps::Map::continuous(prev,live)) {
                // Sweep the leading corners in object space, clipped at
                // the live outline. No extrapolation past a teleport.
                auto u=prev.box,v=r;
                if(u.x>v.x) std::swap(u,v);
                float dx=v.x-u.x;
                auto emit=[&](float a,float b,float lo,float hi,float lo2,float hi2){
                    if(a<b) gaps::clip({a,b,{lo,hi},{lo2,hi2}},current,playerCount,
                        [&](gaps::Band strip){tip->band(strip.x,strip.end,strip.l,strip.r);});
                };
                if(dx<=u.w) {
                    emit(u.x,v.x,u.y,u.y+u.h,std::min(u.y,v.y),std::max(u.y,v.y)+u.h);
                    emit(v.x,u.x+u.w,std::min(u.y,v.y),std::max(u.y,v.y)+u.h,
                                      std::min(u.y,v.y),std::max(u.y,v.y)+u.h);
                    emit(u.x+u.w,v.x+v.w,std::min(u.y,v.y),std::max(u.y,v.y)+u.h,v.y,v.y+v.h);
                }
            }
        }
        CCPoint corners[] = {{r.x,r.y}, {r.x+r.w,r.y}, {r.x+r.w,r.y+r.h}, {r.x,r.y+r.h}};
        for (int i = 0; i < 4; ++i)
            front->drawSegment(corners[i], corners[(i+1)%4], .8f, {1.f,.04f,.04f,1.f});
    }
}

Ref<CCNode> s_back;
double s_heard = -1;
size_t counted = 0;
int totals[12]{};


} // namespace

static CCNode* buildView(GJBaseGameLayer* layer) {
    counted=0;
    std::fill_n(totals,12,0);
    auto parent = layer->m_objectLayer->getParent();
    if (parent && Mod::get()->getSettingValue<bool>("projection-background")) {
        auto size = CCDirector::get()->getWinSize();
        s_back = CCLayerColor::create({43, 50, 62, 42}, size.width * 3, size.height * 3);
        s_back->setPosition({-size.width, -size.height});
        parent->addChild(s_back, layer->m_objectLayer->getZOrder() - 1); // detras del nivel, nunca encima
    }

    auto root = CCNode::create();
    root->setID("projection"_spr);
    trails[0]=trails[1]=nullptr;
    s_heard=-1;
    buildGaps(root);
    layer->m_objectLayer->addChild(root, 10000);
    return root;
}

void projRemove(GJBaseGameLayer* layer) {
    trails[0]=trails[1]=nullptr;
    state().gapTrail.clear();
    state().lastPlayed[0] = state().lastPlayed[1] = {};

    if (s_back) s_back->removeFromParent();
    s_back = nullptr;
    if (auto old = layer->m_objectLayer->getChildByID("projection"_spr)) old->removeFromParent();
    if (layer->m_uiLayer)
        if (auto old = layer->m_uiLayer->getChildByID("proj-hud"_spr)) old->removeFromParent();
}

// en cada frame: rastro del jugador y, a la izquierda, solo los numeros con el color de su banda
void projFrame(GJBaseGameLayer* layer) {
    auto& s = state();
    auto view = layer->m_objectLayer->getChildByID("projection"_spr);
    if (!view) view = buildView(layer);
    drawGaps(layer, view);
    if(s.soloPlayback) {
        if(layer->m_uiLayer)
            if(auto hud=layer->m_uiLayer->getChildByID("proj-hud"_spr)) hud->removeFromParent();
        return;
    }
    if (!layer->m_uiLayer) return;
    auto hud = layer->m_uiLayer->getChildByID("proj-hud"_spr);
    if (!hud) {
        hud = CCNode::create();
        hud->setID("proj-hud"_spr);
        for (int i = 0; i < 12; ++i) {
            auto label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setTag(i);
            label->setScale(static_cast<float>(Mod::get()->getSettingValue<double>("scale")) * 1.1f);
            label->setAnchorPoint({0.f, 1.f});
            hud->addChild(label);
        }
        layer->m_uiLayer->addChild(hud, 1500);
    }
    if(counted>s.results.size() || (counted && s.results[counted-1].time>s.tick)) {
        counted=0;
        std::fill_n(totals,12,0);
        s_heard=-1;
    }
    while (counted<s.results.size() && s.results[counted].time<=s.tick) {
        auto const& r=s.results[counted++];
        if (!shownResult(r)) continue;
        int t=tierOf(r.window);
        if (t>=0 && t<12) ++totals[t];
        if(r.time<=s_heard) continue;
        s_heard = r.time;
        if (s.tick - r.time < 60 && Mod::get()->getSettingValue<bool>("window-sound")) {
            auto file = soundFile(r.window);
            FMODAudioEngine::sharedEngine()->playEffect(file, 1.f, 0.f,
                static_cast<float>(Mod::get()->getSettingValue<double>("sound-volume")));
            videoSound(file);
        }
    }
    float y = CCDirector::get()->getWinSize().height - 4;
    for (int i = 11; i >= 0; --i) {
        auto label = static_cast<CCLabelBMFont*>(hud->getChildByTag(i));
        bool on = i < tiers() && bands()[i].on;
        label->setVisible(on);
        if (!on) continue;
        auto text = std::to_string(totals[i]);
        if (text != label->getString()) label->setString(text.c_str());
        label->setColor(tierColor(i));
        label->setPosition({5.f, y});
        y -= label->getScaledContentHeight() * 0.85f;
    }
}

static void loadSolo(GJGameLevel* level) {
    auto& s=state();
    if(s.last.inputs.empty() || s.mapOnly || s.soloPlayback) return;
    auto source=gaps::identity(s.last);
    if(s.soloSource==source && !s.solo.spans.empty()) return;
    auto prefix=soloPrefix(level,source);
    bool failed=false;
    auto paths=history::files(archiveMap(0).parent_path(),failed);
    std::map<uint64_t,std::filesystem::path> candidates;
    for(auto const& path:paths) {
        auto name=utf(path.stem());
        if(!name.starts_with(prefix)) continue;
        auto id=name.substr(prefix.size());
        if(id.empty() || id.size()>20 || id.find_first_not_of("0123456789")!=std::string::npos) continue;
        auto generation=std::strtoull(id.c_str(),nullptr,10);
        if(generation>s.gapGeneration) candidates[generation]=path;
    }
    for(auto it=candidates.rbegin();it!=candidates.rend();++it) {
        auto data=utils::file::readJson(utf(it->second));
        if(!data) continue;
        auto root=data.unwrap();
        if(!root.isObject() || !root["inputs"].isArray()) continue;
        auto run=parseRun(std::move(root));
        if(run.inputs.empty() || run.end<=0) continue;
        s.swapMap(s.parked);
        projLoad(level,it->first);
        bool valid=s.gapGeneration==it->first && s.gapKey==gaps::identity(run) && !s.gapSpans.empty();
        if(valid) {
            s.solo={};
            s.swapMap(s.solo);
            s.soloSource=source;
            s.soloRun=std::move(run);
        }
        projClear();
        s.swapMap(s.parked);
        if(valid) break;
    }
}

void framegapsReplay() {
    auto& s = state();
    if (busy() || !PlayLayer::get()) return;
    loadSolo(PlayLayer::get()->m_level);
    if(playSoloMap()) return;
    if (s.gapSpans.empty()) return Notification::create("Choose Analyze gaps only or Analyze first", NotificationIcon::Info)->show();
    s.wantProjection = true;
    togglePlayback();
    s.wantProjection = false;
}


} // namespace afw
