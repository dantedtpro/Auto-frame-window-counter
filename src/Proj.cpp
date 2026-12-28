#include "Session.hpp"
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <cstring>

using namespace geode::prelude;

// Proyecciones: por donde pasaron las pruebas que sobrevivieron, dibujado sobre un layout propio.
namespace afw {

void projClear() {
    auto& s = state();
    s.proj.clear(); s.samples.clear(); s.trial.clear(); s.refPos.clear(); s.refHalf.clear(); s.refLift.clear();
}

// en ship la linea sale del cubo que va arriba de la nave
static float lift(PlayerObject* p) {
    return p->m_isShip ? (p->m_isUpsideDown ? -5.f : 5.f) * p->m_vehicleSize : 0.f;
}

// una vez por frame de fisica: solo anota posiciones
void projTick(GJBaseGameLayer* layer) {
    auto& s = state();
    if (!layer->m_player1) return;
    auto pos = layer->m_player1->getPosition();
    size_t t = static_cast<size_t>(s.tick);
    if (s.mode == Mode::Record) s.mine[t % s.mine.size()] = pos.y;
    else if (s.mode != Mode::Analyze || s.dead) return;
    else if (s.phase == 5) {
        if (s.refPos.size() <= t) s.refPos.resize(t + 1, CCPoint{-1.f, 0.f});
        s.refPos[t] = pos;
        if (s.refHalf.size() <= t) s.refHalf.resize(t + 1, 15.f);
        s.refHalf[t] = layer->m_player1->getObjectRect().size.height / 2;
        if (s.refLift.size() <= t) s.refLift.resize(t + 1, 0.f);
        s.refLift[t] = lift(layer->m_player1);
    } else if (s.phase == 0) s.trial.push_back({s.tick, pos.y});
}

void projEnd(bool survived) {
    auto& s = state();
    if (survived) for (auto const& [t, y] : s.trial) {
        if (t >= static_cast<int>(s.refPos.size()) || std::abs(y - s.refPos[t].y) < 0.5f) continue;
        if (s.samples.size() <= static_cast<size_t>(t)) s.samples.resize(t + 1);
        if (s.samples[t].size() < 64) s.samples[t].push_back(y);
    }
    s.trial.clear();
}

static std::filesystem::path projPath(GJGameLevel* level) {
    return saveDir() / fmt::format("proj3-{}-{}.bin", level->m_levelID.value(), std::string(level->m_levelName).size());
}

// por frame: {x, minimo, 5%, 95%, maximo}
void projBuild(GJGameLevel* level) {
    auto& s = state();
    if (s.refPos.empty() || s.temporary) return;
    s.proj.assign(s.refPos.size(), {});
    for (size_t t = 0; t < s.refPos.size(); ++t) {
        if (s.refPos[t].x < 0) continue;
        std::vector<float> v{s.refPos[t].y};
        if (t < s.samples.size()) v.insert(v.end(), s.samples[t].begin(), s.samples[t].end());
        std::sort(v.begin(), v.end());
        size_t n = v.size() - 1;
        s.proj[t] = {s.refPos[t].x, v.front(), v[n / 20], v[n - n / 20], v.back(), t < s.refHalf.size() ? s.refHalf[t] : 15.f,
            t < s.refLift.size() ? s.refLift[t] : 0.f};
    }
    ByteVector bytes(s.proj.size() * sizeof(State::Slice));
    std::memcpy(bytes.data(), s.proj.data(), bytes.size());
    (void) utils::file::writeBinary(utf(projPath(level)), bytes);
}

void projLoad(GJGameLevel* level) {
    auto res = utils::file::readBinary(utf(projPath(level)));
    if (!res) return;
    auto bytes = res.unwrap();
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
        std::vector<ccColor4F> colors(points.size(), color);
        glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, points.data());
        glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_FLOAT, GL_FALSE, 0, colors.data());
        glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(points.size()));
    }
};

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
    // azul: todo lo que puede ocupar el hitbox; rojo: donde puede ir la linea blanca
    for (int pass = 0; pass < 2; ++pass) {
        auto color = pass ? RED : BLUE;
        auto lines = CCDrawNode::create();
        Strip* strip = nullptr;
        State::Slice last;
        for (size_t t = 0; t < s.proj.size(); t += 4) {
            auto const& a = s.proj[t];
            if (a.x <= 0) continue;
            bool joined = strip && std::abs(a.x - last.x) <= 30;
            auto low = [&](State::Slice const& v) { return v.min + v.lift - (pass ? 0 : v.half); };
            auto high = [&](State::Slice const& v) { return v.max + v.lift + (pass ? 0 : v.half); };
            if (!joined) {
                strip = Strip::create(fade(color, 0.55f));
                root->addChild(strip, pass * 2);
            } else {
                lines->drawSegment({last.x, low(last)}, {a.x, low(a)}, 1.3f, color);
                lines->drawSegment({last.x, high(last)}, {a.x, high(a)}, 1.3f, color);
            }
            strip->add(a.x, low(a), high(a));
            last = a;
        }
        root->addChild(lines, pass * 2 + 1);
    }
    auto green = Strip::create(fade(GREEN, 0.12f));
    green->setID("green");
    root->addChild(green, 4);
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

// en cada frame: rastro del jugador y, a la izquierda, solo los numeros con el color de su banda
void projFrame(GJBaseGameLayer* layer) {
    auto& s = state();
    auto view = layer->m_objectLayer->getChildByID("projection"_spr);
    if (!view) view = buildView(layer);
    auto green = static_cast<Strip*>(view->getChildByID("green"));
    auto trail = static_cast<CCDrawNode*>(view->getChildByID("trail"));
    auto front = static_cast<CCDrawNode*>(view->getChildByID("front"));
    auto me = layer->m_player1;
    auto p = me->getPosition();
    float half = me->getObjectRect().size.height / 2;
    CCPoint center{p.x, p.y + lift(me)};
    front->clear();
    front->drawSegment({p.x + half, p.y - half}, {p.x + half, p.y + half}, 1.3f, GREEN);
    if (s.trailTick >= 0 && s.tick > s.trailTick && std::abs(center.x - s.trail.x) < 60) {
        auto a = s.trail;
        if (green->points.empty()) green->add(a.x, a.y - half, a.y + half);
        green->add(center.x, center.y - half, center.y + half);
        trail->drawSegment({a.x, a.y - half}, {center.x, center.y - half}, 1.3f, GREEN);
        trail->drawSegment({a.x, a.y + half}, {center.x, center.y + half}, 1.3f, GREEN);
        trail->drawSegment(a, center, 0.6f, {1, 1, 1, 1});
    }
    // circulo lleno al apretar, hueco al soltar
    for (auto const& in : s.queue) {
        if (in.time <= s.trailTick || in.time > s.tick || !in.p1) continue;
        if (in.down) trail->drawDot(center, 3.5f, {1, 1, 1, 1});
        else trail->drawCircle(center, 3.5f, {0, 0, 0, 0}, 1.f, {1, 1, 1, 1}, 24);
    }
    s.trail = center;
    s.trailTick = s.tick;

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

void projectionReplay() {
    auto& s = state();
    if (busy() || !PlayLayer::get()) return;
    if (s.proj.empty()) return Notification::create("Analyze the level first", NotificationIcon::Info)->show();
    s.wantProjection = true;
    togglePlayback();
}

} // namespace afw
