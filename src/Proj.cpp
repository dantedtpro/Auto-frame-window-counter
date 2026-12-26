#include "Session.hpp"
#include <Geode/binding/GameObject.hpp>
#include <cstring>

using namespace geode::prelude;

// Proyecciones: por donde pasaron las pruebas que sobrevivieron, dibujado sobre un layout propio.
namespace afw {

void projClear() {
    auto& s = state();
    s.proj.clear(); s.samples.clear(); s.trial.clear(); s.refPos.clear();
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
    return saveDir() / fmt::format("proj-{}-{}.bin", level->m_levelID.value(), std::string(level->m_levelName).size());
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
        s.proj[t] = {s.refPos[t].x, v.front(), v[n / 20], v[n - n / 20], v.back()};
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

static void rect(CCDrawNode* draw, float x1, float y1, float x2, float y2, ccColor4F fill, float border, ccColor4F line) {
    CCPoint v[4] = {{x1, y1}, {x2, y1}, {x2, y2}, {x1, y2}};
    draw->drawPolygon(v, 4, fill, border, line);
}

static CCNode* buildView(GJBaseGameLayer* layer) {
    auto& s = state();
    auto root = CCNode::create();
    root->setID("projection"_spr);
    auto draw = CCDrawNode::create();
    root->addChild(draw);
    float end = 3000;
    for (auto o : CCArrayExt<GameObject*>(layer->m_objects)) end = std::max(end, o->getPositionX() + 3000);
    rect(draw, -3000, -3000, end, 6000, {0.05f, 0.06f, 0.1f, 1.f}, 0, {0, 0, 0, 0}); // fondo liso
    rect(draw, -3000, -3000, end, 90, {0.1f, 0.12f, 0.2f, 1.f}, 0.5f, {0.6f, 0.6f, 0.7f, 1.f}); // piso
    int count = 0;
    for (auto o : CCArrayExt<GameObject*>(layer->m_objects)) {
        auto type = o->m_objectType;
        if (type == GameObjectType::Decoration || ++count > 20000) continue;
        auto r = o->getObjectRect();
        bool solid = type == GameObjectType::Solid || type == GameObjectType::Slope;
        bool hazard = type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
        ccColor4F line = solid ? ccColor4F{0.8f, 0.85f, 1.f, 1.f} : hazard ? ccColor4F{1.f, 0.3f, 0.3f, 1.f}
                                                                           : ccColor4F{1.f, 0.9f, 0.3f, 1.f};
        rect(draw, r.getMinX(), r.getMinY(), r.getMaxX(), r.getMaxY(), {line.r, line.g, line.b, 0.15f}, 0.5f, line);
    }
    // naranja: 90% de las posiciones; blanco: extremos del centro; rojo: extremos del hitbox
    for (size_t t = 4; t < s.proj.size(); t += 4) {
        auto const& a = s.proj[t - 4];
        auto const& b = s.proj[t];
        if (a.x <= 0 || b.x <= 0 || std::abs(b.x - a.x) > 30) continue;
        CCPoint band[4] = {{a.x, a.lo - 1.5f}, {b.x, b.lo - 1.5f}, {b.x, b.hi + 1.5f}, {a.x, a.hi + 1.5f}};
        draw->drawPolygon(band, 4, {1.f, 0.5f, 0.05f, 0.75f}, 0, {0, 0, 0, 0});
        draw->drawSegment({a.x, a.min}, {b.x, b.min}, 0.5f, {1, 1, 1, 1});
        draw->drawSegment({a.x, a.max}, {b.x, b.max}, 0.5f, {1, 1, 1, 1});
        draw->drawSegment({a.x, a.min - 15}, {b.x, b.min - 15}, 0.7f, {1.f, 0.25f, 0.25f, 1.f});
        draw->drawSegment({a.x, a.max + 15}, {b.x, b.max + 15}, 0.7f, {1.f, 0.25f, 0.25f, 1.f});
    }
    auto player = CCDrawNode::create();
    player->setID("me");
    root->addChild(player);
    layer->m_objectLayer->addChild(root, 3000);
    return root;
}

void projRemove(GJBaseGameLayer* layer) {
    if (auto old = layer->m_objectLayer->getChildByID("projection"_spr)) old->removeFromParent();
    if (layer->m_uiLayer)
        if (auto old = layer->m_uiLayer->getChildByID("proj-hud"_spr)) old->removeFromParent();
}

// en cada frame del replay: jugador y, a la izquierda, solo los numeros con el color de su banda
void projFrame(GJBaseGameLayer* layer) {
    auto& s = state();
    auto view = layer->m_objectLayer->getChildByID("projection"_spr);
    if (!view) view = buildView(layer);
    auto player = static_cast<CCDrawNode*>(view->getChildByID("me"));
    player->clear();
    auto p = layer->m_player1->getPosition();
    rect(player, p.x - 15, p.y - 15, p.x + 15, p.y + 15, {1, 1, 1, 0.15f}, 1.f, {1, 1, 1, 1});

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
        if (r.valid() && r.time <= s.tick && t >= 0 && t < 12) ++count[t];
    }
    auto win = CCDirector::get()->getWinSize();
    float y = win.height - 4;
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
