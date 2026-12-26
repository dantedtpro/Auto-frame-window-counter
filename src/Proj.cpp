#include "Session.hpp"
#include <Geode/binding/GameObject.hpp>
#include <cstring>

using namespace geode::prelude;

// Proyecciones: por donde pasaron las pruebas que sobrevivieron, dibujado sobre un layout propio.
namespace afw {

void projClear() {
    auto& s = state();
    s.proj.clear(); s.samples.clear(); s.trial.clear(); s.refPos.clear(); s.refHalf.clear();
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
    return saveDir() / fmt::format("proj2-{}-{}.bin", level->m_levelID.value(), std::string(level->m_levelName).size());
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
        s.proj[t] = {s.refPos[t].x, v.front(), v[n / 20], v[n - n / 20], v.back(), t < s.refHalf.size() ? s.refHalf[t] : 15.f};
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
    // celeste: todo lo que puede ocupar el hitbox; rojo: donde puede ir el centro
    auto area = [&](State::Slice const& a, State::Slice const& b, float la, float lb, float ha, float hb, ccColor3B c) {
        CCPoint q[4] = {{a.x, la}, {b.x, lb}, {b.x, hb}, {a.x, ha}};
        draw->drawPolygon(q, 4, {c.r / 255.f, c.g / 255.f, c.b / 255.f, 0.35f}, 0, {0, 0, 0, 0});
    };
    auto edges = [&](State::Slice const& a, State::Slice const& b, float la, float lb, float ha, float hb, ccColor4F c) {
        draw->drawSegment({a.x, la}, {b.x, lb}, 1.f, c);
        draw->drawSegment({a.x, ha}, {b.x, hb}, 1.f, c);
    };
    for (size_t pass = 0; pass < 2; ++pass)
        for (size_t t = 4; t < s.proj.size(); t += 4) {
            auto const& a = s.proj[t - 4];
            auto const& b = s.proj[t];
            if (a.x <= 0 || b.x <= 0 || std::abs(b.x - a.x) > 30) continue;
            if (pass == 0) {
                area(a, b, a.min - a.half, b.min - b.half, a.max + a.half, b.max + b.half, {40, 130, 230});
                edges(a, b, a.min - a.half, b.min - b.half, a.max + a.half, b.max + b.half, {0.2f, 0.55f, 0.95f, 1.f});
            } else {
                area(a, b, a.min, b.min, a.max, b.max, {240, 70, 70});
                edges(a, b, a.min, b.min, a.max, b.max, {1.f, 0.25f, 0.28f, 1.f});
            }
        }
    auto trail = CCDrawNode::create(); // rastro verde y blanco, se va agregando
    trail->setID("trail");
    root->addChild(trail);
    s.trailTick = -1;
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
    auto trail = static_cast<CCDrawNode*>(view->getChildByID("trail"));
    player->clear();
    auto p = layer->m_player1->getPosition();
    float half = layer->m_player1->getObjectRect().size.height / 2;
    rect(player, p.x - half, p.y - half, p.x + half, p.y + half, {0.2f, 0.9f, 0.3f, 0.25f}, 1.2f, {0.25f, 0.95f, 0.35f, 1.f});
    if (s.trailTick >= 0 && s.tick > s.trailTick && std::abs(p.x - s.trail.x) < 60) {
        auto a = s.trail;
        CCPoint q[4] = {{a.x, a.y - half}, {p.x, p.y - half}, {p.x, p.y + half}, {a.x, a.y + half}};
        trail->drawPolygon(q, 4, {0.2f, 0.9f, 0.3f, 0.3f}, 0, {0, 0, 0, 0});
        trail->drawSegment(q[0], q[1], 0.9f, {0.25f, 0.95f, 0.35f, 1.f});
        trail->drawSegment(q[3], q[2], 0.9f, {0.25f, 0.95f, 0.35f, 1.f});
        trail->drawSegment(a, p, 0.6f, {1, 1, 1, 1});
    }
    // punto lleno al apretar, hueco al soltar (en cualquier modo)
    for (auto const& in : s.queue) {
        if (in.time <= s.trailTick || in.time > s.tick || !in.p1) continue;
        if (in.down) trail->drawDot(p, 4.f, {1, 1, 1, 1});
        else trail->drawCircle(p, 4.f, {0, 0, 0, 0}, 1.2f, {1, 1, 1, 1}, 24);
    }
    s.trail = p;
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
