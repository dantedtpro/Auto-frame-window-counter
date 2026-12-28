#include "Session.hpp"
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <cstring>

using namespace geode::prelude;

// Proyecciones: por donde pasaron las pruebas que sobrevivieron, dibujado sobre un layout propio.
namespace afw {

void projClear() {
    auto& s = state();
    s.gapReferenceSafe = false;
    s.gapMap.columns.clear();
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
    auto pos = layer->m_player1->getPosition();
    size_t t = static_cast<size_t>(s.tick);
    if (s.mode == Mode::Play && s.framegaps) {
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        for (int i = 0; i < (dual ? 2 : 1); ++i) {
            auto b = boxOf(i ? layer->m_player2 : layer->m_player1);
            auto& prev = s.lastPlayed[i];
            if ((!i || s.wasDual) && prev.w == b.w && prev.h == b.h) {
                float dx = b.x - prev.x, dy = b.y - prev.y;
                float delta = std::min(std::abs(dx), std::abs(dy));
                if (std::max(std::abs(dx), std::abs(dy)) < 10.f && delta > .35f) {
                    int steps = std::min(10, static_cast<int>(std::ceil(delta / .35f)));
                    for (int k = 1; k < steps; ++k)
                        s.gapTrail.push_back({prev.x + dx*k/steps, prev.y + dy*k/steps, b.w, b.h});
                }
            }
            s.gapTrail.push_back(b);
            prev = b;
        }
        s.wasDual = dual;
        return;
    }
    if (s.mode == Mode::Record) s.mine[t % s.mine.size()] = pos.y;
    else if (s.mode != Mode::Analyze || s.dead) return;
    else if (s.phase == 5) {
        if (s.refPos.size() <= t) s.refPos.resize(t + 1, CCPoint{-1.f, 0.f});
        s.refPos[t] = pos;
        if (s.refHalf.size() <= t) s.refHalf.resize(t + 1, 15.f);
        s.refHalf[t] = layer->m_player1->getObjectRect().size.height / 2;
        if (s.refLift.size() <= t) s.refLift.resize(t + 1, 0.f);
        s.refLift[t] = lift(layer->m_player1);
        if (s.temporary) return;
        s.gapTrial.push_back(boxOf(layer->m_player1));
        if (layer->m_gameState.m_isDualMode && layer->m_player2)
            s.gapTrial.push_back(boxOf(layer->m_player2));
    } else if (s.phase == 0 || s.phase == 7 || s.phase == 1) {
        if (s.quick || s.temporary || fastChecking()) return;
        if (s.phase == 7 && s.tick < s.probes[s.probeAt].press) return;
        if (t < s.refPos.size() && std::abs(pos.y - s.refPos[t].y) >= .5f)
            s.trial.push_back({s.tick, pos.y});
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        if (!s.gapReferenceSafe || dual || t >= s.refPos.size() || pos.x != s.refPos[t].x || pos.y != s.refPos[t].y)
            s.gapTrial.push_back(boxOf(layer->m_player1));
        if (dual) s.gapTrial.push_back(boxOf(layer->m_player2));
    }
}

void projEnd(bool survived) {
    auto& s = state();
    if (s.phase == 5) s.gapReferenceSafe = survived;
    for (auto box : s.gapTrial) s.gapMap.add(box, survived);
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
    return saveDir() / fmt::format("proj3-{}-{}.bin", level->m_levelID.value(), std::string(level->m_levelName).size());
}

// Keep the two legacy percentile slots for binary compatibility.
void projBuild(GJGameLevel* level) {
    auto& s = state();
    if (s.refPos.empty() || s.temporary || s.quick) return;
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
    ByteVector bytes(s.proj.size() * sizeof(State::Slice));
    std::memcpy(bytes.data(), s.proj.data(), bytes.size());
    // Keep the old format readable. Bind the sidecar to the exact projection bytes.
    (void) utils::file::writeBinary(utf(projPath(level)), bytes);
    auto offset = bytes.size();
    bytes.resize(offset + s.gapSpans.size() * sizeof(gaps::Span));
    if (!s.gapSpans.empty())
        std::memcpy(bytes.data() + offset, s.gapSpans.data(), bytes.size() - offset);
    (void) utils::file::writeBinary(utf(projPath(level).replace_extension(".gaps")), bytes);
}

void projLoad(GJGameLevel* level) {
    projClear();
    auto res = utils::file::readBinary(utf(projPath(level)));
    if (!res) return;
    auto bytes = res.unwrap();
    if (bytes.empty() || bytes.size() % sizeof(State::Slice)) return;
    auto extra = utils::file::readBinary(utf(projPath(level).replace_extension(".gaps")));
    if (extra) {
        auto data = extra.unwrap();
        if (data.size() > bytes.size() && (data.size() - bytes.size()) % sizeof(gaps::Span) == 0 &&
            std::memcmp(data.data(), bytes.data(), bytes.size()) == 0) {
            state().gapSpans.resize((data.size() - bytes.size()) / sizeof(gaps::Span));
            std::memcpy(state().gapSpans.data(), data.data() + bytes.size(), data.size() - bytes.size());
        }
    }
    state().proj.resize(bytes.size() / sizeof(State::Slice));
    std::memcpy(state().proj.data(), bytes.data(), state().proj.size() * sizeof(State::Slice));
}

// si saliste del camino seguro: cuanto antes de morir y hacia donde (sirve sin importar tu patron de clicks)
std::string corridorReport() {
    auto& s = state();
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
    std::vector<gaps::Box> history;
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
    void rim(float x, float x2, float y, float y2, float radius) {
        float feather = .55f;
        quad(x,x2,y-radius-feather,y-radius,y2-radius-feather,y2-radius,0,1);
        quad(x,x2,y-radius,y+radius,y2-radius,y2+radius);
        quad(x,x2,y+radius,y+radius+feather,y2+radius,y2+radius+feather,1,0);
    }
    void draw() override {
        if (points.empty() && history.empty()) return;
        auto win = CCDirector::get()->getWinSize();
        float a = convertToNodeSpace({0, 0}).x;
        float b = convertToNodeSpace({win.width, 0}).x;
        float c = convertToNodeSpace({0, win.height}).x;
        float d = convertToNodeSpace({win.width, win.height}).x;
        if (right < std::min({a,b,c,d}) || left > std::max({a,b,c,d})) return;
        if (!history.empty()) {
            points.clear();
            for (auto box : history)
                gaps::outside(box, current, playerCount, [&](gaps::Box r) { rect(r.x, r.y, r.w, r.h); });
        }
        Strip::draw();
    }
};

Tiles* played = nullptr;
void buildGaps(CCNode* root) {
    auto& s = state();
    auto red = Tiles::make(root, 0, {0.93f, .09f, .09f, .70f});
    red->rect(-10000000.f, -10000000.f, 20000000.f, 20000000.f);
    bool fallback = s.gapSpans.empty();
    if (fallback) { // pre-1.23 cache: only the surviving envelope is known
        gaps::Map legacy;
        for (auto const& a : s.proj)
            if (a.x > 0) legacy.add({a.x - a.half, a.min - a.half, 2*a.half, a.max-a.min+2*a.half}, true);
        s.gapSpans = legacy.finish();
        // Discard this approximation once the mesh has been built.
    }
    struct Batch { Tiles *safe, *edge, *failed; };
    std::unordered_map<int, Batch> chunks;
    gaps::contours(s.gapSpans, [&](gaps::Span const& a, gaps::Range l, gaps::Range r) {
        auto& batch = chunks[a.x / 512];
        float x = static_cast<float>(a.x);
        if (a.safe) {
            if (!batch.safe) {
                batch.safe = Tiles::make(root, 2, {.38f, .92f, .55f, .82f});
                batch.edge = Tiles::make(root, 3, {.67f, 1.f, .72f, .95f});
            }
            batch.safe->quad(x,x+1,l.low,l.high,r.low,r.high);
            float w = std::min({.95f, (l.high-l.low)*.22f, (r.high-r.low)*.22f});
            batch.edge->rim(x,x+1,l.low+w,r.low+w,w);
            batch.edge->rim(x,x+1,l.high-w,r.high-w,w);
        } else {
            if (!batch.failed) batch.failed = Tiles::make(root, 1, {1.f, .61f, .39f, .64f});
            batch.failed->quad(x,x+1,l.low,l.high,r.low,r.high);
        }
    });
    if (fallback) s.gapSpans.clear();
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
    auto paint = [&](gaps::Box r) {
        if (!played || played->history.size() >= 1000)
            played = Tiles::make(view, 4, {.13f, .65f, .95f, 1.f});
        played->history.push_back(r);
        played->left = std::min(played->left, r.x);
        played->right = std::max(played->right, r.x + r.w);
    };
    for (auto r : s.gapTrail) paint(r);
    s.gapTrail.clear();
    for (int n = 0; n < playerCount; ++n) {
        auto r = current[n];
        CCPoint corners[] = {{r.x,r.y}, {r.x+r.w,r.y}, {r.x+r.w,r.y+r.h}, {r.x,r.y+r.h}};
        for (int i = 0; i < 4; ++i)
            front->drawSegment(corners[i], corners[(i+1)%4], .8f, {1.f,.04f,.04f,1.f});
    }
}

std::vector<Ref<GameObject>> s_hidden; // decoracion escondida mientras se ven las proyecciones
Ref<CCNode> s_back;
double s_heard = -1;

ccColor4F const BLUE{0.14f, 0.52f, 0.92f, 1.f}, RED{0.93f, 0.26f, 0.29f, 1.f}, GREEN{0.3f, 0.93f, 0.35f, 1.f};
ccColor4F fade(ccColor4F c, float a) { return {c.r * 0.7f, c.g * 0.7f, c.b * 0.7f, a}; }
} // namespace

void projHide() {
    for (auto const& o : s_hidden) o->setVisible(false);
}

// el nivel real en modo layout: sin decoracion, con sus portales, orbes y pads de siempre
static CCNode* buildView(GJBaseGameLayer* layer) {
    auto& s = state();
    s_hidden.clear();
    for (auto o : CCArrayExt<GameObject*>(layer->m_objects)) {
        if (o->m_objectType != GameObjectType::Decoration || o->m_isHide) continue;
        o->m_isHide = true;
        o->setVisible(false);
        s_hidden.push_back(o);
    }
    auto parent = layer->m_objectLayer->getParent();
    if (parent && Mod::get()->getSettingValue<bool>("projection-background")) {
        auto size = CCDirector::get()->getWinSize();
        s_back = CCLayerColor::create({43, 50, 62, 255}, size.width * 3, size.height * 3);
        s_back->setPosition({-size.width, -size.height});
        parent->addChild(s_back, layer->m_objectLayer->getZOrder() - 1); // detras del nivel, nunca encima
    }

    auto root = CCNode::create();
    root->setID("projection"_spr);
    if (s.framegaps) {
        played = nullptr;
        s_heard = -1;
        buildGaps(root);
        layer->m_objectLayer->addChild(root, 10000);
        return root;
    }
    // Every physics tick, with a break at teleports. Ship lift applies to
    // the white centre line, never to the actual blue collision rectangle.
    for (int pass = 0; pass < 2; ++pass) {
        auto color = pass ? RED : BLUE;
        Tiles *fill = nullptr, *lines = nullptr;
        State::Slice last;
        bool have = false;
        for (auto const& a : s.proj) {
            if (a.x <= 0) { have = false; continue; }
            if (have && std::abs(a.x-last.x) <= 12 && std::abs(a.min-last.min) < 60 &&
                std::abs(a.max-last.max) < 60 && a.x != last.x) {
                if (!fill || fill->points.size() >= 3000) {
                    fill = Tiles::make(root, pass*2, fade(color, .55f));
                    lines = Tiles::make(root, pass*2+1, color);
                }
                auto low = [&](State::Slice const& v) { return v.min + (pass ? v.lift : -v.half); };
                auto high = [&](State::Slice const& v) { return v.max + (pass ? v.lift : v.half); };
                fill->quad(last.x,a.x,low(last),high(last),low(a),high(a));
                lines->rim(last.x,a.x,low(last),low(a),.85f);
                if (high(a) != low(a) || high(last) != low(last))
                    lines->rim(last.x,a.x,high(last),high(a),.85f);
            }
            last = a;
            have = true;
        }
    }
    auto green = Tiles::make(root, 4, fade(GREEN, .12f));
    green->setID("green");
    auto trail = CCDrawNode::create(); // bordes verdes, linea blanca y circulos
    trail->setID("trail");
    root->addChild(trail, 5);
    auto front = CCDrawNode::create();
    front->setID("front");
    root->addChild(front, 6);
    s.trailTick = -1;
    s_heard = -1;
    layer->m_objectLayer->addChild(root, -1); // debajo de los objetos y del jugador
    return root;
}

void projRemove(GJBaseGameLayer* layer) {
    played = nullptr;
    state().gapTrail.clear();
    state().lastPlayed[0] = state().lastPlayed[1] = {};
    state().wasDual = false;
    for (auto const& o : s_hidden) {
        o->m_isHide = false;
        o->setVisible(true);
    }
    s_hidden.clear();
    if (s_back) s_back->removeFromParent();
    s_back = nullptr;
    if (auto old = layer->m_objectLayer->getChildByID("projection"_spr)) old->removeFromParent();
    if (layer->m_uiLayer)
        if (auto old = layer->m_uiLayer->getChildByID("proj-hud"_spr)) old->removeFromParent();
}

static void drawClassic(GJBaseGameLayer* layer, CCNode* view) {
    auto& s = state();
    auto green = static_cast<Tiles*>(view->getChildByID("green"));
    auto trail = static_cast<CCDrawNode*>(view->getChildByID("trail"));
    auto front = static_cast<CCDrawNode*>(view->getChildByID("front"));
    auto me = layer->m_player1;
    auto p = me->getPosition();
    auto box = boxOf(me);
    CCPoint center{p.x, p.y + lift(me)};
    front->clear();
    front->drawSegment({box.x + box.w, box.y}, {box.x + box.w, box.y + box.h}, 1.3f, GREEN);
    if (s.trailTick >= 0 && s.tick > s.trailTick && std::abs(center.x - s.trail.x) < 60 &&
        std::abs(center.y - s.trail.y) < 60) {
        auto a = s.trail;
        auto b = s.lastBox;
        green->quad(a.x, center.x, b.y, b.y + b.h, box.y, box.y + box.h);
        trail->drawSegment({a.x, b.y}, {center.x, box.y}, 1.3f, GREEN);
        trail->drawSegment({a.x, b.y + b.h}, {center.x, box.y + box.h}, 1.3f, GREEN);
        trail->drawSegment(a, center, 0.6f, {1, 1, 1, 1});
    }
    s.lastBox = box;
    // circulo lleno al apretar, hueco al soltar
    auto it = std::upper_bound(s.queue.begin(), s.queue.end(), s.trailTick,
        [](int tick, Input const& item) { return tick < item.time; });
    for (; it != s.queue.end() && it->time <= s.tick; ++it) {
        auto const& in = *it;
        if (!in.p1) continue;
        if (in.down) trail->drawDot(center, 3.5f, {1, 1, 1, 1});
        else trail->drawCircle(center, 3.5f, {0, 0, 0, 0}, 1.f, {1, 1, 1, 1}, 24);
    }
    s.trail = center;
    s.trailTick = s.tick;

}

// en cada frame: rastro del jugador y, a la izquierda, solo los numeros con el color de su banda
void projFrame(GJBaseGameLayer* layer) {
    auto& s = state();
    auto view = layer->m_objectLayer->getChildByID("projection"_spr);
    if (!view) view = buildView(layer);
    if (s.framegaps) drawGaps(layer, view);
    else drawClassic(layer, view);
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
    int count[12] = {};
    for (auto const& r : s.results) {
        int t = tierOf(r.window);
        if (shownResult(r) && r.time <= s.tick && t < 12) ++count[t];
    }
    for (auto const& r : s.results) {
        if (!shownResult(r) || r.time > s.tick || r.time <= s_heard) continue;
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
        auto text = std::to_string(count[i]);
        if (text != label->getString()) label->setString(text.c_str());
        label->setColor(tierColor(i));
        label->setPosition({5.f, y});
        y -= label->getScaledContentHeight() * 0.85f;
    }
}

static void startProjection(bool framegaps) {
    auto& s = state();
    if (busy() || !PlayLayer::get()) return;
    if (s.proj.empty()) return Notification::create("Analyze the level first", NotificationIcon::Info)->show();
    s.wantProjection = true;
    s.wantGaps = framegaps;
    togglePlayback();
    s.wantProjection = s.wantGaps = false;
}

void projectionReplay() { startProjection(false); }
void framegapsReplay() { startProjection(true); }

} // namespace afw
