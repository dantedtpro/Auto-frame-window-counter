#include "Session.hpp"
#include <Geode/binding/EditorUI.hpp>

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

static void drawMarkers(GJBaseGameLayer* layer) {
    auto objects = layer->m_objectLayer;
    if (auto old = objects->getChildByID("markers"_spr)) old->removeFromParent();
    if (!setting<bool>("markers")) return;
    auto root = CCNode::create();
    root->setID("markers"_spr);
    double max = setting<double>("ring-max");
    int count = 0;
    for (auto const& r : state().results) {
        if (!r.valid() || r.window > max || ++count > 1500) continue;
        auto c = tierColor(tierOf(r.window));
        auto one = CCNode::create();
        one->setTag(static_cast<int>(r.time)); // para mostrarlo recien al pasar
        auto ring = CCDrawNode::create();
        ring->drawCircle({r.x, r.y}, 10.f, {0, 0, 0, 0}, 2.5f, {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f}, 32);
        one->addChild(ring);
        auto label = CCLabelBMFont::create(fmt::format("{}{:.3g}{}", r.stale ? "~" : "", r.window, r.tag).c_str(), "bigFont.fnt");
        label->setScale(0.35f);
        label->setColor(c);
        label->setAnchorPoint({1.f, 0.5f});
        label->setPosition({r.x - 13.f, r.y});
        one->addChild(label);
        root->addChild(one);
    }
    objects->addChild(root, 1500);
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
    bool allowed = inEditor() || (pl && pl->m_isPracticeMode);
    if (!allowed || busy() || !setting<bool>("timing-bar")) return;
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
    auto parent = hudParent(layer);
    if (!parent) return;
    auto& s = state();
    if (s.introLeft <= 0)
        if (auto card = parent->getChildByID("intro"_spr)) card->removeFromParent();
    if (s.markersDirty && !busy()) { s.markersDirty = false; drawMarkers(layer); }
    if (auto markers = layer->m_objectLayer->getChildByID("markers"_spr)) {
        bool after = setting<bool>("rings-after-pass") && (s.mode == Mode::Play || PlayLayer::get());
        for (auto node : CCArrayExt<CCNode*>(markers->getChildren()))
            node->setVisible(!after || node->getTag() <= s.tick);
    }
    drawBar(parent);

    auto hud = parent->getChildByID("hud"_spr);
    if (!hud) {
        hud = CCNode::create();
        hud->setID("hud"_spr);
        auto add = [&](std::string const& id) {
            auto label = CCLabelBMFont::create("", "bigFont.fnt");
            label->setID(id);
            hud->addChild(label);
        };
        for (int i = 0; i < TIERS; ++i) add(fmt::format("tier-{}", i));
        for (auto id : {"ms", "hz", "share", "lstar", "percent", "info"}) add(id);
        parent->addChild(hud, 1000);
    }
    hud->setVisible(setting<bool>("overlay"));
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

    bool has = !s.results.empty() && s.mode != Mode::Analyze;
    float y = win.height - 3;
    int count[TIERS] = {};
    Result const* last = nullptr;
    for (auto const& r : s.results) {
        if (!r.valid() || !passed(r)) continue;
        ++count[tierOf(r.window)];
        if (!last || r.time > last->time) last = &r;
    }
    for (int i = TIERS - 1; i >= 0; --i) {
        put(fmt::format("tier-{}", i), has && setting<bool>("tiers") ? fmt::format("{}: {}", tierShort(i), count[i]) : "",
            {4.f, y}, {0.f, 1.f}, tierColor(i), 1.f);
        y -= line;
    }
    // ms y Hz del ultimo click: aparece, dura y se reemplaza
    bool show = has && setting<bool>("show-ms") && last &&
        s.tick - last->time <= setting<double>("ms-seconds") * 240;
    double ms = show ? last->window * 1000.0 / 240.0 : 0;
    put("ms", show ? fmt::format("{:.2f}ms", ms) : "", {4.f, y}, {0.f, 1.f}, {200, 200, 200}, 1.f);
    put("hz", show && ms > 0 ? fmt::format("{:.0f}Hz", 1000.0 / ms) : "", {4.f, y - line}, {0.f, 1.f}, {200, 200, 200}, 1.f);

    bool precisionOn = has && s.lstar > 0 && setting<bool>("show-precision");
    std::pair<double, double> prefix = precisionOn ? prefixPrecision() : std::pair<double, double>{};
    bool running = setting<std::string>("precision-shows") == "Acumulada";
    put("lstar", precisionOn ? fmt::format("{:.2f}", running ? prefix.second : s.lstar) : "",
        {4.f, 3.f}, {0.f, 0.f}, {255, 255, 255}, 1.f);
    put("share", precisionOn ? fmt::format("{:.2f}%", prefix.first) : "",
        {4.f, 3.f + line}, {0.f, 0.f}, {255, 255, 255}, 1.f);

    auto pl = PlayLayer::get();
    bool percent = pl && has && setting<bool>("show-percent");
    put("percent", percent ? fmt::format("{:.2f}%", pl->getCurrentPercent()) : "",
        {win.width / 2, win.height - 3}, {0.5f, 1.f}, {255, 255, 255}, 0.9f);
    if (pl && pl->m_percentageLabel && percent) pl->m_percentageLabel->setVisible(false);

    drawNote(hud, scale);

    // estado y avisos, abajo a la derecha (nunca en el video)
    put("info", recording() ? "" : overlayText(), {win.width - 4, 3.f}, {1.f, 0.f}, {255, 255, 255}, 0.55f);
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
    auto sub = setting<int64_t>("max-window");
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
        static int const lo[] = {0, 1, 2, 3, 4, 5, 6, 8, 10}, hi[] = {1, 2, 3, 4, 5, 6, 8, 10, 12};
        for (int i = TIERS - 1; i >= 0; --i) {
            y -= row;
            auto fp = lo[i] == 0 ? std::string(">240Hz FP") : fmt::format("<{:.0f}Hz FP", 240.0 / lo[i]);
            line(fmt::format("{}-{} Frames ({})", lo[i], hi[i], fp), x, y, 0.4f, 1, tierColor(i), rw);
            y -= row;
            line(fmt::format("({:.1f}-{:.1f}ms)", lo[i] * 1000 / 240.0, hi[i] * 1000 / 240.0), x, y, 0.4f, 1, tierColor(i), rw);
        }
    }
    parent->addChild(card, 2000);
    s.introLeft = static_cast<float>(setting<double>("intro-seconds"));
}

} // namespace afw
