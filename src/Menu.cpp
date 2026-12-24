#include "Session.hpp"
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/utils/cocos.hpp>
#include <algorithm>

using namespace geode::prelude;

namespace afw {
namespace {

struct Opt { char const* key; char type; char const* label; char const* help; char const* choices; double step, lo, hi; };
Opt const OPTIONS[] = {
#include "Options.inc"
};
constexpr size_t OPT_ROWS = 8, MACRO_ROWS = 7;
constexpr float CX = 280.f; // center of the content panel

int s_tab = 0; // remembered between openings

class MenuPopup : public Popup {
    geode::Function<void()> m_resume;
    CCNode* m_page = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_tabs = nullptr;
    std::vector<FoundMacro> m_macros;
    bool m_scanned = false, m_scanning = false, m_byDifficulty = false;
    int m_selected = -1;
    size_t m_macroPage = 0, m_optPage = 0;

    CCMenuItemSpriteExtra* button(CCMenu* menu, std::string const& text, CCPoint pos, float maxWidth,
                                  geode::Function<void()> action, char const* texture = "GJ_button_01.png") {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", texture, 0.8f);
        sprite->setScale(std::min(0.6f, maxWidth / sprite->getContentWidth()));
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [action = std::move(action)](auto) mutable { action(); });
        item->setPosition(pos);
        menu->addChild(item);
        return item;
    }

    CCLabelBMFont* label(std::string const& text, CCPoint pos, float scale, ccColor3B color = {255, 255, 255},
                         float width = 320.f, float anchor = 0.5f, char const* font = "bigFont.fnt") {
        auto l = CCLabelBMFont::create(text.c_str(), font);
        l->limitLabelWidth(width, scale, 0.05f);
        l->setAnchorPoint({anchor, 0.5f});
        l->setPosition(pos);
        l->setColor(color);
        m_page->addChild(l);
        return l;
    }

    bool init(geode::Function<void()> resume) {
        if (!Popup::init(460.f, 290.f, "GJ_square02.png")) return false;
        m_resume = std::move(resume);
        this->setTitle("Auto Frame Window");
        if (auto logo = CCSprite::create("afw-button.png"_spr)) {
            logo->setScale(34.f / logo->getContentWidth());
            logo->setPosition({58.f, 265.f});
            m_mainLayer->addChild(logo);
        }
        auto panel = CCLayerColor::create({0, 0, 0, 80}, 336.f, 240.f);
        panel->setPosition({112.f, 12.f});
        m_mainLayer->addChild(panel);
        m_tabs = CCMenu::create();
        m_tabs->setPosition({0.f, 0.f});
        m_mainLayer->addChild(m_tabs, 3);
        drawTabs();
        rebuild();
        return true;
    }

    void drawTabs() {
        m_tabs->removeAllChildren();
        char const* names[] = {"Home", "Macros", "Clicks", "Heatmap", "Train", "Options", "Bands"};
        for (int i = 0; i < 7; ++i)
            button(m_tabs, names[i], {58.f, 232.f - i * 34.f}, 92.f, [this, i] { s_tab = i; later(); },
                i == s_tab ? "GJ_button_02.png" : "GJ_button_04.png");
    }

    // rebuild next frame, so a button is never deleted while it runs
    void later() {
        Loader::get()->queueInMainThread([self = Ref(this)] { self->drawTabs(); self->rebuild(); });
    }

    void rebuild() {
        if (m_page) m_page->removeFromParent();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page, 2);
        m_menu = CCMenu::create();
        m_menu->setPosition({0.f, 0.f});
        m_page->addChild(m_menu, 2);
        switch (s_tab) {
            case 1: macros(); break;
            case 2: clicks(); break;
            case 3: heatmap(); break;
            case 4: train(); break;
            case 5: options(); break;
            case 6: bandsPage(); break;
            default: home();
        }
    }

    // close the menu and the pause screen, then act
    void run(void (*action)()) {
        auto resume = std::move(m_resume);
        this->onClose(nullptr);
        if (resume) resume();
        action();
    }

    void home() {
        auto const& results = state().results;
        double hardest = 0;
        std::vector<int> counts(tiers()); int valid = 0, perfects = 0;
        for (auto const& r : results) {
            if (!r.valid()) continue;
            ++valid;
            if (int t = tierOf(r.window); t >= 0) ++counts[t];
            if (r.window <= Mod::get()->getSettingValue<double>("perfect")) ++perfects;
            if (hardest == 0 || r.window < hardest) hardest = r.window;
        }
        bool done = state().lstar > 0;
        label("Level precision", {CX, 236.f}, 0.35f, {170, 200, 255});
        label(done ? fmt::format("{:.2f}", state().lstar) : "Not analyzed", {CX, 212.f}, 0.85f);
        label(done ? fmt::format("{} clicks  |  hardest {:.3g}f  |  {} frame perfects", valid, hardest, perfects)
                   : "Play the level once, or pick a file in Macros", {CX, 188.f}, 0.35f);
        float step = 324.f / tiers();
        for (int i = 0; i < tiers(); ++i) {
            int t = tiers() - 1 - i;
            float x = 118.f + step * (i + 0.5f);
            auto chip = CCLayerColor::create({0, 0, 0, 100}, step - 4, 40.f);
            chip->setPosition({x - (step - 4) / 2, 130.f});
            m_page->addChild(chip, -1);
            label(tierShort(t), {x, 160.f}, 0.28f, tierColor(t), step - 6);
            label(std::to_string(counts[t]), {x, 142.f}, 0.45f, tierColor(t), step - 6);
        }
        button(m_menu, "Analyze", {170.f, 100.f}, 100.f, [this] { run(toggleAnalysis); });
        button(m_menu, "Replay", {280.f, 100.f}, 100.f, [this] { run(togglePlayback); });
        button(m_menu, "Record video", {390.f, 100.f}, 100.f, [this] { run(recordVideo); });
        button(m_menu, "Report", {170.f, 62.f}, 100.f, [] { exportReport(); }, "GJ_button_04.png");
        button(m_menu, "Recalculate", {280.f, 62.f}, 100.f, [this] { run(reanalyze); }, "GJ_button_04.png");
        button(m_menu, "Undo repair", {390.f, 62.f}, 100.f, [] { restoreMacro(); }, "GJ_button_04.png");
        button(m_menu, "All settings", {CX, 30.f}, 110.f, [] { openSettingsPopup(Mod::get()); }, "GJ_button_05.png");
    }

    void refreshMacros() {
        if (m_scanning) return;
        m_scanning = true;
        m_selected = -1;
        m_macroPage = 0;
        scanMacros([self = Ref(this)](std::vector<FoundMacro> found) {
            self->m_macros = std::move(found);
            self->m_scanned = true;
            self->m_scanning = false;
            if (s_tab == 1 && self->getParent()) self->rebuild();
        });
    }

    void macros() {
        if (!m_scanned) refreshMacros();
        label(m_scanning ? std::string("Searching your computer...")
                         : fmt::format("{} macro files found. Pick one, then Analyze.", m_macros.size()),
            {CX, 240.f}, 0.33f, {170, 200, 255});
        size_t pages = std::max<size_t>(1, (m_macros.size() + MACRO_ROWS - 1) / MACRO_ROWS);
        m_macroPage = std::min(m_macroPage, pages - 1);
        for (size_t row = 0; row < MACRO_ROWS; ++row) {
            size_t i = m_macroPage * MACRO_ROWS + row;
            if (i >= m_macros.size()) break;
            float y = 216.f - row * 24.f;
            auto text = fmt::format("{}  ({})", m_macros[i].name, m_macros[i].folder);
            button(m_menu, text, {CX, y}, 320.f, [this, i] { m_selected = static_cast<int>(i); later(); },
                static_cast<int>(i) == m_selected ? "GJ_button_02.png" : "GJ_button_05.png");
        }
        button(m_menu, "<", {128.f, 30.f}, 26.f, [this] { if (m_macroPage) --m_macroPage; later(); });
        label(fmt::format("{}/{}", m_macroPage + 1, pages), {157.f, 30.f}, 0.3f, {255, 255, 255}, 30.f);
        button(m_menu, ">", {186.f, 30.f}, 26.f, [this] { ++m_macroPage; later(); });
        button(m_menu, "Refresh", {232.f, 30.f}, 56.f, [this] { refreshMacros(); later(); }, "GJ_button_04.png");
        button(m_menu, "My attempts", {310.f, 30.f}, 86.f, [this] { forgetImport(); later(); }, "GJ_button_04.png");
        button(m_menu, "Analyze", {402.f, 30.f}, 80.f, [this] {
            if (m_selected < 0 || m_selected >= static_cast<int>(m_macros.size()))
                return Notification::create("Pick a macro first", NotificationIcon::Info)->show();
            if (useMacro(m_macros[m_selected].path)) run(toggleAnalysis);
        });
    }

    void clicks() {
        auto list = state().results;
        std::erase_if(list, [](Result const& r) { return !r.valid(); });
        if (list.empty()) { label("Analyze the level first", {CX, 135.f}, 0.45f); return; }
        if (m_byDifficulty) std::stable_sort(list.begin(), list.end(),
            [](Result const& a, Result const& b) { return a.window < b.window; });
        button(m_menu, m_byDifficulty ? "Sorted by difficulty" : "Sorted by position", {CX, 236.f}, 160.f,
            [this] { m_byDifficulty = !m_byDifficulty; later(); }, "GJ_button_04.png");
        auto scroll = ScrollLayer::create(CCSize{330.f, 200.f});
        scroll->setPosition({115.f, 16.f});
        m_page->addChild(scroll);
        size_t shown = std::min<size_t>(list.size(), 200);
        float height = std::max(200.f, shown * 18.f);
        scroll->m_contentLayer->setContentSize({330.f, height});
        for (size_t i = 0; i < shown; ++i) {
            auto const& r = list[i];
            auto text = fmt::format("{:.1f}%  {}{}  {}{:.3g}{}f  (-{:.3g} / +{:.3g})",
                state().end > 0 ? r.time * 100.0 / state().end : 0.0, r.down ? "press" : "release",
                r.p1 ? "" : " P2", r.stale ? "~" : "", r.window, r.tag, r.early, r.late);
            if (r.extra) text += "  [NOT NEEDED]";
            if (r.shift != 0) text += fmt::format("  moved {:+.3g}f", r.shift);
            if (r.gain > 0) text += fmt::format("  route {:+.3g}f", r.move);
            if (r.chainLo >= 0) text += fmt::format("  next {:.3g}-{:.3g}f", r.chainLo, r.chainHi);
            auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            l->limitLabelWidth(318.f, 0.35f, 0.05f);
            l->setColor(tierColor(tierOf(r.window)));
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition({6.f, height - 9.f - i * 18.f});
            scroll->m_contentLayer->addChild(l);
        }
        scroll->scrollToTop();
    }

    void heatmap() {
        auto list = clickList();
        if (list.empty()) { label("Analyze the level first", {CX, 135.f}, 0.45f); return; }
        auto heat = heatMap(list);
        auto draw = CCDrawNode::create();
        m_page->addChild(draw);
        int worst = 0;
        for (int i = 0; i < BINS; ++i) {
            if (heat[i] > heat[worst]) worst = i;
            float v = static_cast<float>(heat[i]), x = 125.f + i * 15.6f;
            ccColor4F color{std::min(1.f, 2 * v), std::min(1.f, 2 - 2 * v), 0.2f, 1.f};
            CCPoint p[4] = {{x, 60.f}, {x + 13, 60.f}, {x + 13, 62 + v * 130}, {x, 62 + v * 130}};
            draw->drawPolygon(p, 4, color, 0.f, color);
        }
        label(fmt::format("Hardest part: {}% - {}%", worst * 5, worst * 5 + 5), {CX, 232.f}, 0.45f);
        label("0%", {132.f, 45.f}, 0.3f);
        label("50%", {CX, 45.f}, 0.3f);
        label("100%", {426.f, 45.f}, 0.3f);
    }

    void train() {
        struct Row { double chance; Result const* r; int n; };
        std::vector<Row> rows;
        double all = 1, sum = 0;
        int samples = 0, n = 0;
        for (auto const& r : state().results) {
            ++n;
            if (!r.valid()) continue;
            sum += r.habit.sum;
            samples += r.habit.n;
            if (r.habit.n < 5) continue;
            double p = std::max(1e-6, r.habit.chance(r.early, r.late));
            all *= p;
            rows.push_back({p, &r, n});
        }
        if (rows.empty()) {
            label("Play a few attempts after analyzing", {CX, 145.f}, 0.45f);
            label("(each click needs at least 5 tries)", {CX, 120.f}, 0.35f, {170, 200, 255});
            return;
        }
        double bias = sum / samples;
        label(fmt::format("You click {:.2f}f {} on average", std::abs(bias), bias > 0 ? "late" : "early"), {CX, 232.f}, 0.45f);
        label(fmt::format("About {:.0f} attempts to pass {} tracked clicks", std::min(1.0 / all, 1e12), rows.size()),
            {CX, 205.f}, 0.35f, {170, 200, 255});
        label("Practice these first", {CX, 175.f}, 0.45f);
        std::sort(rows.begin(), rows.end(), [](Row const& a, Row const& b) { return a.chance < b.chance; });
        for (size_t i = 0; i < std::min<size_t>(rows.size(), 5); ++i) {
            auto const& r = *rows[i].r;
            double move = aim(r.early, r.late);
            auto tip = std::abs(move) < 0.5 ? std::string("good reference")
                : fmt::format("aim {:.1f}f {}", std::abs(move), move > 0 ? "later" : "earlier");
            label(fmt::format("#{} ({:.0f}%): {:.0f}% hit rate, {}", rows[i].n,
                state().end > 0 ? r.time * 100 / state().end : 0.0, rows[i].chance * 100, tip),
                {CX, 145.f - i * 24.f}, 0.33f, tierColor(tierOf(r.window)));
        }
    }

    void changed() { saveBands(); state().markersDirty = true; later(); }

    void bandsPage() {
        label("Color", {135.f, 240.f}, 0.3f);
        label("From", {200.f, 240.f}, 0.3f);
        label("To", {300.f, 240.f}, 0.3f);
        label("Show", {385.f, 240.f}, 0.3f);
        for (int i = 0; i < std::min(tiers(), 12); ++i) {
            float y = 224.f - i * 16.f;
            auto swatch = CCLayerColor::create({bands()[i].color.r, bands()[i].color.g, bands()[i].color.b, 255}, 22.f, 13.f);
            auto pick = CCMenuItemExt::createSpriteExtra(swatch, [this, i](auto) {
                auto popup = ColorPickPopup::create(bands()[i].color);
                popup->setCallback([self = Ref(this), i](ccColor4B const& c) {
                    if (i < tiers()) bands()[i].color = {c.r, c.g, c.b};
                    self->changed();
                });
                popup->show();
            });
            pick->setPosition({135.f, y});
            m_menu->addChild(pick);
            for (int side = 0; side < 2; ++side) {
                float x = side ? 300.f : 200.f;
                auto value = side ? bands()[i].hi : bands()[i].lo;
                auto move = [this, i, side](double d) {
                    auto& v = side ? bands()[i].hi : bands()[i].lo;
                    v = std::clamp((v >= 999 ? 13.0 : v) + d, 0.0, 999.0);
                    changed();
                };
                button(m_menu, "-", {x - 34.f, y}, 14.f, [move] { move(-0.5); });
                label(value >= 999 ? std::string("max") : fmt::format("{:g}", value), {x, y}, 0.32f, tierColor(i), 40.f);
                button(m_menu, "+", {x + 34.f, y}, 14.f, [move] { move(0.5); });
            }
            button(m_menu, bands()[i].on ? "On" : "Off", {385.f, y}, 30.f, [this, i] { bands()[i].on = !bands()[i].on; changed(); },
                bands()[i].on ? "GJ_button_01.png" : "GJ_button_06.png");
            button(m_menu, "X", {430.f, y}, 16.f, [this, i] {
                if (tiers() > 1) bands().erase(bands().begin() + i);
                changed();
            }, "GJ_button_06.png");
        }
        button(m_menu, "Add band", {220.f, 24.f}, 80.f, [this] {
            if (tiers() < 12) bands().push_back({12, 14, {255, 255, 255}, true});
            changed();
        });
        button(m_menu, "Reset", {340.f, 24.f}, 70.f, [this] { resetBands(); changed(); }, "GJ_button_04.png");
    }

    void change(Opt const& o, int dir) {
        auto mod = Mod::get();
        if (o.type == 'b') mod->setSettingValue<bool>(o.key, !mod->getSettingValue<bool>(o.key));
        else if (o.type == 'i') mod->setSettingValue<int64_t>(o.key, static_cast<int64_t>(std::clamp(
            static_cast<double>(mod->getSettingValue<int64_t>(o.key)) + dir * o.step, o.lo, o.hi)));
        else if (o.type == 'f') mod->setSettingValue<double>(o.key,
            std::clamp(mod->getSettingValue<double>(o.key) + dir * o.step, o.lo, o.hi));
        else if (o.type == 's') {
            std::vector<std::string> values;
            std::string all = o.choices;
            for (size_t a = 0; a <= all.size();) {
                auto b = std::min(all.find('|', a), all.size());
                values.push_back(all.substr(a, b - a));
                a = b + 1;
            }
            auto now = mod->getSettingValue<std::string>(o.key);
            auto it = std::find(values.begin(), values.end(), now);
            size_t i = it == values.end() ? 0 : (it - values.begin() + 1) % values.size();
            mod->setSettingValue<std::string>(o.key, values[i]);
        }
        state().markersDirty = true;
        later();
    }

    void options() {
        size_t total = std::size(OPTIONS), pages = (total + OPT_ROWS - 1) / OPT_ROWS;
        m_optPage = std::min(m_optPage, pages - 1);
        for (size_t row = 0; row < OPT_ROWS; ++row) {
            size_t i = m_optPage * OPT_ROWS + row;
            if (i >= total) break;
            Opt const& o = OPTIONS[i];
            float y = 236.f - row * 25.f;
            label(o.label, {120.f, y}, 0.33f, {255, 255, 255}, 170.f, 0.f);
            button(m_menu, "!", {432.f, y}, 20.f, [&o] { FLAlertLayer::create(o.label, o.help, "OK")->show(); },
                "GJ_button_02.png");
            if (o.type == 'b') {
                bool on = Mod::get()->getSettingValue<bool>(o.key);
                button(m_menu, on ? "On" : "Off", {370.f, y}, 50.f, [this, &o] { change(o, 1); },
                    on ? "GJ_button_01.png" : "GJ_button_06.png");
            } else if (o.type == 's') {
                button(m_menu, Mod::get()->getSettingValue<std::string>(o.key), {370.f, y}, 90.f, [this, &o] { change(o, 1); });
            } else if (o.type == 't') {
                button(m_menu, "Edit", {370.f, y}, 50.f, [] { openSettingsPopup(Mod::get()); }, "GJ_button_04.png");
            } else {
                auto value = o.type == 'i' ? std::to_string(Mod::get()->getSettingValue<int64_t>(o.key))
                                           : fmt::format("{:.4g}", Mod::get()->getSettingValue<double>(o.key));
                button(m_menu, "-", {335.f, y}, 20.f, [this, &o] { change(o, -1); });
                label(value, {370.f, y}, 0.35f, {255, 230, 120}, 44.f);
                button(m_menu, "+", {405.f, y}, 20.f, [this, &o] { change(o, 1); });
            }
        }
        button(m_menu, "<", {220.f, 28.f}, 30.f, [this, pages] { m_optPage = (m_optPage + pages - 1) % pages; later(); });
        label(fmt::format("Page {}/{}", m_optPage + 1, pages), {CX, 28.f}, 0.35f);
        button(m_menu, ">", {340.f, 28.f}, 30.f, [this, pages] { m_optPage = (m_optPage + 1) % pages; later(); });
    }

public:
    static MenuPopup* create(geode::Function<void()> resume) {
        auto ret = new MenuPopup();
        if (ret->init(std::move(resume))) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

} // namespace

void openMenu(geode::Function<void()> resume) {
    MenuPopup::create(std::move(resume))->show();
}

} // namespace afw
