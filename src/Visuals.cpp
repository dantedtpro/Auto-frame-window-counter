#include "Session.hpp"
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>

using namespace geode::prelude;

namespace afw {

static CCNode* hudParent(GJBaseGameLayer* layer) {
    if (inEditor()) return LevelEditorLayer::get()->m_editorUI;
    return layer->m_uiLayer;
}

static void setText(CCLabelBMFont* label, std::string const& text) {
    if (text != label->getString()) label->setString(text.c_str());
}

template <class T> static T setting(char const* key) { return Mod::get()->getSettingValue<T>(key); }

static bool passed(Result const& r) { return r.time <= state().tick; }

static bool listed(Result const& r) {
    int t = tierOf(r.window);
    return shownResult(r) && t < 12 && bands()[t].on;
}

static bool watching() {
    if (inEditor()) return LevelEditorLayer::get()->m_playbackMode == PlaybackMode::Playing;
    return state().mode == Mode::Play ||
        (state().mode == Mode::Record && !state().quietAfterReplay &&
         setting<bool>("hud-in-gameplay") && !state().temporary);
}

// precision acumulada hasta el ultimo click pasado, en % de la del nivel (se recalcula solo si cambia)
static std::pair<double, double> prefixPrecision() {
    static size_t lastCount = 0;
    static double lastTotal = -1, value = 0;
    auto& s = state();
    std::vector<Timing> list;
    for (auto const& r : s.results)
        if (passed(r) && r.valid() && r.window > 0) list.push_back({r.time / 240.0, r.window});
    if (list.size() != lastCount || s.lstar != lastTotal) {
        lastCount = list.size();
        lastTotal = s.lstar;
        value = precision(list, {setting<double>("respawn"), setting<double>("target-hours") * 3600.0,
            setting<double>("nerve"), setting<double>("fatigue")});
    }
    return {s.lstar > 0 ? std::min(100.0, value * 100 / s.lstar) : 0, value};
}

static CCLabelBMFont* deathLabel(CCNode* parent) {
    auto death = static_cast<CCLabelBMFont*>(parent->getChildByID("death"_spr));
    if (!death) {
        death = CCLabelBMFont::create("", "bigFont.fnt");
        death->setID("death"_spr);
        death->setScale(0.28f);
        death->setAnchorPoint({1.f, 0.f});
        death->setPosition({CCDirector::get()->getWinSize().width - 4, 3.f});
        parent->addChild(death, 1000);
    }
    return death;
}

void clearRings(GJBaseGameLayer* layer) {
    if (layer && layer->m_objectLayer)
        if (auto old = layer->m_objectLayer->getChildByID("markers"_spr)) old->removeFromParent();
    state().markersBuilt = false;
    state().markersDirty = true;
}

void clearReplayHUD(GJBaseGameLayer* layer) {
    clearRings(layer);
    if (auto parent = hudParent(layer))
        for (auto id : {"hud"_spr, "intro"_spr, "proj-hud"_spr})
            if (auto node = parent->getChildByID(id)) node->removeFromParent();
}

static void drawMarkers(GJBaseGameLayer* layer) {
    auto objects = layer->m_objectLayer;
    if (auto old = objects->getChildByID("markers"_spr)) old->removeFromParent();
    state().markersBuilt = false;
    if (!setting<bool>("markers")) return;
    auto root = CCNode::create();
    root->setID("markers"_spr);
    int count = 0;
    for (auto const& r : state().results) {
        if (r.valid() && !listed(r)) continue;
        if (++count > 1500) continue;
        auto c = r.valid() ? tierColor(tierOf(r.window)) : ccColor3B{160, 160, 160};
        auto one = CCNode::create();
        one->setTag(static_cast<int>(r.time)); // para mostrarlo recien al pasar
        for (auto at : {CCPoint{r.x, r.y}, CCPoint{r.x2, r.y2}}) { // en dual, un aro por jugador (cuenta una vez)
            if (at.x == 0 && at.y == 0) continue;
            if (auto ring = CCSprite::create("ring.png"_spr)) {
                ring->setScale(26.f / ring->getContentWidth());
                ring->setColor(c);
                ring->setPosition(at);
                one->addChild(ring);
            }
        }
        auto label = CCLabelBMFont::create(!r.valid() ? "?" : fmt::format("{}{}{}", r.stale ? "~" : "",
            r.fine ? fmt::format("{:.2f}", r.window) : fmt::format("{:.3g}", r.window), r.tag).c_str(), "bigFont.fnt");
        label->setScale(0.42f);
        label->setColor(c);
        label->setAnchorPoint({1.f, 0.5f});
        label->setPosition({r.x - 15.f, r.y});
        one->addChild(label);
        root->addChild(one);
    }
    objects->addChild(root, 1500);
    state().markersBuilt = true;
}

// Barra de ritmo: solo practica y editor
static void drawBar(CCNode* parent) {
    auto draw = static_cast<CCDrawNode*>(parent->getChildByID("bar"_spr));
    if (!draw) {
        draw = CCDrawNode::create();
        draw->setID("bar"_spr);
        parent->addChild(draw, 999);
    }
    draw->clear();
    auto& s = state();
    auto pl = PlayLayer::get();
    bool allowed = (inEditor() && LevelEditorLayer::get()->m_playbackMode == PlaybackMode::Playing) ||
        (pl && pl->m_isPracticeMode);
    if (!allowed || busy() || !setting<bool>("rhythm-bar")) return;
    double ahead = setting<int64_t>("bar-frames");
    auto win = CCDirector::get()->getWinSize();
    float cursor = win.width / 2 - 100, y = 40, k = static_cast<float>(220 / ahead);
    auto box = [&](float a, float b, float h, ccColor4F color) {
        CCPoint v[4] = {{a, y - h}, {b, y - h}, {b, y + h}, {a, y + h}};
        draw->drawPolygon(v, 4, color, 0.f, color);
    };
    box(cursor - 20, cursor + 220, 1, {1, 1, 1, 0.35f});
    for (auto const& r : s.results) {
        double d = r.time - s.tick;
        if (!r.valid() || d + r.late < -4 || d > ahead) continue;
        auto c = tierColor(tierOf(r.window));
        box(cursor + static_cast<float>(d - r.early - 0.5) * k, cursor + static_cast<float>(d + r.late + 0.5) * k,
            r.down ? 8.f : 4.f, {c.r / 255.f, c.g / 255.f, c.b / 255.f, 0.85f});
    }
    box(cursor - 1, cursor + 1, 13, {1, 1, 1, 1});
}

// Aclaraciones arriba a la derecha; cada (numero) con el color de su rango
static void drawNote(CCNode* hud, float scale) {
    auto& s = state();
    Result const* found = nullptr;
    if (s.mode != Mode::Analyze && setting<bool>("show-notes"))
        for (auto const& r : s.results)
            if (!r.note.empty() && passed(r) && s.tick - r.time <= setting<double>("note-seconds") * 240 &&
                (!found || r.time > found->time)) found = &r;
    auto text = found ? found->note : std::string();
    auto node = hud->getChildByID("note");
    if (node && static_cast<CCString*>(node->getUserObject()) && text == static_cast<CCString*>(node->getUserObject())->getCString()) return;
    if (node) node->removeFromParent();
    node = CCNode::create();
    node->setID("note");
    node->setUserObject(CCString::create(text));
    hud->addChild(node);
    auto win = CCDirector::get()->getWinSize();
    float y = win.height - 3, height = 26.f * scale;
    size_t start = 0;
    while (start < text.size()) {
        auto end = std::min(text.find('\n', start), text.size());
        auto line = text.substr(start, end - start);
        auto row = CCNode::create();
        float x = 0;
        for (size_t i = 0; i < line.size();) {
            bool number = line[i] == '(';
            size_t next = number ? line.find(')', i) + 1 : line.find('(', i);
            next = std::min(next, line.size());
            auto label = CCLabelBMFont::create(line.substr(i, next - i).c_str(), "bigFont.fnt");
            if (number) label->setColor(tierColor(tierOf(std::atof(line.c_str() + i + 1))));
            label->setScale(scale * 0.8f);
            label->setAnchorPoint({0.f, 1.f});
            label->setPosition({x, 0.f});
            x += label->getScaledContentWidth();
            row->addChild(label);
            i = next;
        }
        float fit = std::min(1.f, win.width * 0.62f / std::max(x, 1.f));
        row->setScale(fit);
        row->setPosition({win.width - 4 - x * fit, y});
        node->addChild(row);
        y -= height;
        start = end + 1;
    }
}

// HUD estilo video: contadores arriba-izq, ms/Hz debajo, precision abajo-izq, % arriba
void refreshVisuals(GJBaseGameLayer* layer) {
    auto& s = state();
    bool rings = plan::showRings(inEditor(), s.showInEditor, s.mode == Mode::Play,
                                 s.mode == Mode::Analyze, s.projection);
    if (!rings && s.markersBuilt) clearRings(layer);
    auto parent = hudParent(layer);
    if (!parent) return;
    if (s.introLeft <= 0)
        if (auto card = parent->getChildByID("intro"_spr)) card->removeFromParent();
    // jugando normal: nada de HUD ni aros, solo el texto al morir
    if (s.mode == Mode::Record && s.introLeft <= 0 && !inEditor() && !watching()) {
        if (!s.idle) {
            if (auto hud = parent->getChildByID("hud"_spr)) hud->setVisible(false);
            drawBar(parent);
            s.idle = true;
        }
        auto death = deathLabel(parent);
        death->setVisible(true);
        setText(death, overlayText());
        auto pl = PlayLayer::get();
        if (pl && pl->m_isPracticeMode && setting<bool>("rhythm-bar")) drawBar(parent);
        return;
    }
    s.idle = false;
    if (s.markersDirty && rings) { s.markersDirty = false; drawMarkers(layer); }
    if (auto markers = layer->m_objectLayer->getChildByID("markers"_spr)) {
        markers->setVisible(rings);
        bool after = setting<bool>("rings-after-pass") && (s.mode == Mode::Play || PlayLayer::get());
        for (auto node : CCArrayExt<CCNode*>(markers->getChildren()))
            node->setVisible(!after || node->getTag() <= s.tick);
    }
    if (s.projection && s.mode == Mode::Play) { // vista de proyecciones: sin aros ni contador normal
        if (auto markers = layer->m_objectLayer->getChildByID("markers"_spr)) markers->setVisible(false);
        for (auto id : {"hud"_spr, "death"_spr, "bar"_spr})
            if (auto node = parent->getChildByID(id)) node->setVisible(false);
        if (s.introLeft <= 0) projFrame(layer);
        return;
    }
    if (auto node = parent->getChildByID("death"_spr)) node->setVisible(true);
    if (auto node = parent->getChildByID("bar"_spr)) node->setVisible(true);

    // texto de muerte, aparte del HUD
    setText(deathLabel(parent), s.mode == Mode::Record ? overlayText() : std::string());

    drawBar(parent);
    bool active = watching() || s.mode == Mode::Analyze;
    if (auto old = parent->getChildByID("hud"_spr)) old->setVisible(active);
    if (!active) return;

    auto hud = parent->getChildByID("hud"_spr);
    if (!hud) {
        hud = CCNode::create();
        hud->setID("hud"_spr);
        auto add = [&](std::string const& id) {
            auto label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID(id);
            hud->addChild(label);
        };
        for (int i = 0; i < 12; ++i) {
            add(fmt::format("tier-{}", i));
            add(fmt::format("num-{}", i));
        }
        for (auto id : {"ms", "hz", "share", "lstar", "percent", "info"}) add(id);
        parent->addChild(hud, 1000);
    }
    hud->setVisible(s.mode == Mode::Analyze || setting<bool>("overlay"));
    if (!hud->isVisible()) return;

    auto win = CCDirector::get()->getWinSize();
    float scale = static_cast<float>(setting<double>("scale"));
    auto opacity = static_cast<GLubyte>(setting<int64_t>("opacity"));
    float line = 32.f * scale * 0.82f;
    auto put = [&](std::string const& id, std::string const& text, CCPoint pos, CCPoint anchor, ccColor3B color, float size) {
        auto label = static_cast<CCLabelBMFont*>(hud->getChildByID(id));
        label->setVisible(!text.empty());
        setText(label, text);
        label->setScale(scale * size);
        label->setOpacity(opacity);
        label->setColor(color);
        label->setAnchorPoint(anchor);
        label->setPosition(pos);
    };

    // en el editor el contador solo se ve mientras probas
    bool has = !s.results.empty() && s.mode != Mode::Analyze && watching();
    float y = win.height - 3;
    int count[12] = {};
    Result const* last = nullptr;
    for (auto const& r : s.results) {
        if (!listed(r) || !passed(r)) continue;
        ++count[tierOf(r.window)];
        if (!last || r.time > last->time) last = &r;
    }
    // sonido al aparecer cada ventana
    static double heard = -1;
    if (s.tick < heard) heard = -1;
    if (has && last && last->time > heard) {
        heard = last->time;
        if (s.tick - last->time < 60 && setting<bool>("window-sound")) {
            auto file = soundFile(last->window);
            FMODAudioEngine::sharedEngine()->playEffect(file, 1.f, 0.f, static_cast<float>(setting<double>("sound-volume")));
            videoSound(file);
        }
    }
    // contador en dos columnas: nombre y cantidad
    bool counters = has && setting<bool>("tiers");
    bool colon = setting<bool>("band-colon");
    float column = 0;
    for (int i = 0; i < std::min(tiers(), 12) && counters; ++i) {
        if (!bands()[i].on) continue;
        auto name = static_cast<CCLabelBMFont*>(hud->getChildByID(fmt::format("tier-{}", i)));
        setText(name, tierShort(i) + (colon ? ":" : ""));
        column = std::max(column, name->getContentWidth() * scale);
    }
    column += 4.f + static_cast<float>(setting<double>("band-gap")) * scale;
    float step = line * static_cast<float>(setting<double>("band-spacing"));
    bool bigFirst = setting<std::string>("band-order") == "Big first";
    // el numero del ultimo click late un momento
    int hot = last && setting<bool>("band-highlight") && s.tick - last->time < 120 ? tierOf(last->window) : -1;
    float pulse = hot >= 0 ? 1.f + 0.3f * std::max(0.f, 1.f - static_cast<float>(s.tick - last->time) / 120.f) : 1.f;
    for (int k = 0; k < 12; ++k) {
        int i = bigFirst ? 11 - k : k;
        bool on = counters && i < tiers() && bands()[i].on;
        put(fmt::format("tier-{}", i), on ? tierShort(i) + (colon ? ":" : "") : "", {4.f, y}, {0.f, 1.f}, tierColor(i), 1.f);
        put(fmt::format("num-{}", i), on ? std::to_string(count[i]) : "",
            {column, y - line / 2}, {0.f, 0.5f}, i == hot ? ccColor3B{255, 255, 255} : tierColor(i), i == hot ? pulse : 1.f);
        if (on) y -= step;
    }
    // ms y Hz del ultimo click: aparece, dura y se reemplaza
    bool show = has && setting<bool>("show-ms") && last &&
        s.tick - last->time <= setting<double>("ms-seconds") * 240;
    double ms = show ? last->window * 1000.0 / 240.0 : 0;
    put("ms", show ? fmt::format("{:.2f}ms", ms) : "", {4.f, y}, {0.f, 1.f}, {200, 200, 200}, 1.f);
    put("hz", show && ms > 0 ? fmt::format("{:.0f}Hz", 1000.0 / ms) : "", {4.f, y - line}, {0.f, 1.f}, {200, 200, 200}, 1.f);

    bool precisionOn = has && s.lstar > 0 && setting<bool>("show-precision");
    std::pair<double, double> prefix = precisionOn ? prefixPrecision() : std::pair<double, double>{};
    bool running = setting<std::string>("precision-shows") == "Running";
    put("lstar", precisionOn ? fmt::format("{:.2f}", running ? prefix.second : s.lstar) : "",
        {4.f, 3.f}, {0.f, 0.f}, {255, 255, 255}, 1.f);
    put("share", precisionOn ? fmt::format("{:.2f}%", prefix.first) : "",
        {4.f, 3.f + line}, {0.f, 0.f}, {255, 255, 255}, 1.f);

    put("percent", "", {0.f, 0.f}, {0.f, 0.f}, {255, 255, 255}, 1.f); // queda el porcentaje normal de GD

    drawNote(hud, scale);

    // progreso del analisis: panel abajo al centro
    auto panel = static_cast<CCLayerColor*>(hud->getChildByID("panel"));
    if (!panel) {
        panel = CCLayerColor::create({0, 0, 0, 200}, 260.f, 52.f);
        panel->setID("panel");
        auto bar = CCLayerColor::create({110, 230, 130, 255}, 240.f, 5.f);
        bar->setID("fill");
        bar->setPosition({10.f, 6.f});
        panel->addChild(bar);
        hud->addChild(panel, -1);
    }
    bool analyzing = s.mode == Mode::Analyze && !recording();
    panel->setVisible(analyzing);
    panel->setPosition({win.width / 2 - 130.f, 6.f});
    panel->getChildByID("fill")->setScaleX(progress());
    static_cast<CCLayerColor*>(panel->getChildByID("fill"))->ignoreAnchorPointForPosition(false);
    panel->getChildByID("fill")->setAnchorPoint({0.f, 0.f});
    auto info = static_cast<CCLabelBMFont*>(hud->getChildByID("info"));
    put("info", recording() || s.mode == Mode::Record ? "" : overlayText(),
        analyzing ? CCPoint{win.width / 2, 36.f} : CCPoint{win.width - 4, 3.f},
        analyzing ? CCPoint{0.5f, 0.5f} : CCPoint{1.f, 0.f}, {255, 255, 255}, 0.55f);
    info->setScale(analyzing ? 0.36f : scale * 0.55f);
    info->setOpacity(255);
    info->setAlignment(kCCTextAlignmentCenter);
}

// pantalla de espera antes de las proyecciones; las palabras entre () van de su color
void showProjectionCard(GJBaseGameLayer* layer) {
    auto parent = layer ? hudParent(layer) : nullptr;
    if (!parent) return;
    auto win = CCDirector::get()->getWinSize();
    auto card = CCLayerColor::create({0, 0, 0, 255});
    card->setID("intro"_spr);
    if (state().framegaps) {
        auto line = [&](std::string text, float y, float scale, ccColor3B color) {
            auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            label->setColor(color);
            label->setScale(std::min(scale * win.height / 320.f, (win.width - 28.f) /
                std::max(1.f, label->getContentSize().width)));
            label->setPosition({win.width * .5f, win.height * y});
            card->addChild(label);
        };
        line(std::string(layer->m_level->m_levelName) + " with Framegaps", .81f, .86f, {255,255,255});
        line("Places you can be and still survive", .54f, .68f, {40,255,60});
        line("Deadly or unreachable", .42f, .68f, {255,40,40});
        line(state().gapSpans.empty() ? "Reanalyze to show failed paths" :
             "Places you can reach but die later", .33f, .44f, {255,145,115});
        line("The path actually played", .21f, .68f, {40,174,255});
    } else {
        char const* lines[] = {"Projections (Accurate Gaps)", "", "(RED) shows the possible positions", "of the centre that (WHITE) survives",
            "(SKY) shows the possible hitboxes", "that (GREEN) survives"};
        float y = win.height * 0.82f;
        for (std::string line : lines) {
            auto row = CCNode::create();
            float x = 0;
            for (size_t i = 0; i < line.size();) {
                // cada palabra entre () que sea un color se pinta
                size_t open = line.find('(', i), close = open == std::string::npos ? open : line.find(')', open);
                size_t next = open == std::string::npos ? line.size() : open > i ? open : close + 1;
                auto part = line.substr(i, next - i);
                auto label = CCLabelBMFont::create(part.c_str(), "bigFont.fnt");
                if (part == "(RED)") label->setColor({255, 65, 65});
                if (part == "(SKY)") label->setColor({60, 160, 255});
                if (part == "(GREEN)") label->setColor({65, 255, 75});
                label->setScale(0.65f);
                label->setAnchorPoint({0.f, 0.5f});
                label->setPosition({x, 0.f});
                x += label->getScaledContentWidth();
                row->addChild(label);
                i = next;
            }
            float fit = std::min(1.f, (win.width - 30) / std::max(x, 1.f));
            row->setScale(fit);
            row->setPosition({(win.width - x * fit) / 2, y});
            card->addChild(row);
            y -= win.height * 0.12f;
        }
    }
    parent->addChild(card, 2000);
    if (state().mode == Mode::Play) stopSong();
    state().introLeft = static_cast<float>(std::max(3.0, setting<double>("intro-seconds")));
}

void showIntro(GJBaseGameLayer* layer) {
    auto parent = hudParent(layer);
    if (!parent) return;
    auto& s = state();
    auto win = CCDirector::get()->getWinSize();
    auto card = CCLayerColor::create({0, 0, 0, 255});
    card->setID("intro"_spr);
    auto line = [&](std::string const& text, float x, float y, float size, float anchor, ccColor3B color, float width) {
        if (text.empty()) return;
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->limitLabelWidth(width, size, 0.05f);
        label->setAnchorPoint({anchor, 0.5f});
        label->setPosition({x, y});
        label->setColor(color);
        card->addChild(label);
    };
    float h = win.height, left = win.width * 0.03f, lw = win.width * 0.5f;
    auto title = setting<std::string>("intro-title");
    auto sub = measureLimit();
    auto mode = setting<std::string>("subframe");
    int div = mode == "1/2" ? 2 : mode == "1/4" ? 4 : mode == "1/8" ? 8 : mode == "1/16" ? 16 : 1;
    line(title.empty() ? std::string(layer->m_level->m_levelName) : title, left, h * 0.80f, 0.9f, 0, {255, 255, 255}, lw);
    line(setting<std::string>("intro-subtitle"), left, h * 0.70f, 0.9f, 0, {255, 255, 255}, lw);
    line(div > 1 ? "CBF Timings" : "Timings", left, h * 0.50f, 0.9f, 0, {255, 255, 255}, lw);
    line(fmt::format("Counter ({}F)", sub), left, h * 0.40f, 0.9f, 0, {255, 255, 255}, lw);
    line(fmt::format("@{}HzP", 240 * div), left, h * 0.30f, 0.9f, 0, {255, 255, 255}, lw);
    line("(Precision is not Difficulty)", left, h * 0.14f, 0.55f, 0, {140, 140, 140}, lw);
    line(s.lstar > 0 ? fmt::format("Raw Precision ({:.0f}h): {:.2f}", setting<double>("target-hours"), s.lstar) : "",
        left, h * 0.06f, 0.55f, 0, {255, 255, 255}, lw);
    if (setting<bool>("intro-legend")) {
        float x = win.width - 4, rw = win.width * 0.43f, row = h / 19.5f, y = h - row * 0.6f;
        line(div > 1 ? "240Hz \"Frames\" w/ CBF" : "240Hz \"Frames\"", x, y, 0.4f, 1, {255, 255, 255}, rw);
        for (int i = tiers() - 1; i >= 0; --i) {
            y -= row;
            auto const& b = bands()[i];
            auto fp = b.lo <= 0 ? std::string(">240Hz FP") : fmt::format("<{:.0f}Hz FP", 240.0 / b.lo);
            line(fmt::format("{} Frames ({})", tierShort(i), fp), x, y, 0.4f, 1, tierColor(i), rw);
            y -= row;
            line(b.hi >= 999 ? fmt::format("({:.1f}ms+)", b.lo * 1000 / 240.0)
                : fmt::format("({:.1f}-{:.1f}ms)", b.lo * 1000 / 240.0, b.hi * 1000 / 240.0), x, y, 0.4f, 1, tierColor(i), rw);
        }
    }
    parent->addChild(card, 2000);
    if (state().mode == Mode::Play) stopSong();
    s.introLeft = static_cast<float>(setting<double>("intro-seconds"));
}

} // namespace afw
