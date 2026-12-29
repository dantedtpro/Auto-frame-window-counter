#include "Session.hpp"
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/cocos.hpp>
#include <algorithm>
#include <string_view>

using namespace geode::prelude;

namespace afw {
namespace {

struct Opt { char const* key; char type; char const* label; char const* help; char const* choices; double step, lo, hi; char const* section; };
Opt const OPTIONS[] = {
#include "Options.inc"
};
constexpr size_t MACRO_ROWS = 5;
constexpr float CX = 280.f; // center of the content panel

int s_tab = 0; // remembered between openings

class MenuPopup : public Popup {
    geode::Function<void()> m_resume;
    CCNode* m_page = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_tabs = nullptr;
    std::vector<FoundMacro> m_macros;
    bool m_categories = true;
    bool m_scanned = false, m_scanning = false, m_byDifficulty = false;
    std::string m_query, m_inUse;
    CCNode* m_rows = nullptr;
    size_t m_macroPage = 0, m_optPage = 0, m_clickPage = 0;
    size_t m_analysisPage = 0;

    CCMenuItemSpriteExtra* button(CCMenu* menu, std::string const& text, CCPoint pos, float maxWidth,
                                  geode::Function<void()> action, char const* texture = "GJ_button_01.png") {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", texture, 0.8f);
        sprite->setScale(std::min(0.6f, maxWidth / sprite->getContentWidth()));
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [action = std::move(action)](auto) mutable { action(); });
        item->setPosition(pos);
        menu->addChild(item);
        return item;
    }

    CCLabelBMFont* label(std::string const& text, CCPoint pos, float scale, ccColor3B color = {240,244,248},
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
        this->setTitle("Auto Frame Window 1.30.0");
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
        char const* names[] = {"Home", "Macros", "Analysis", "Clicks", "Heatmap", "Train", "Bands", "Modes", "Options"};
        for (int i = 0; i < 9; ++i)
            tile(m_tabs,names[i],58.f,232.f-i*26.f,92.f,22.f,[this,i] {
                s_tab=i; m_categories=true; later();
            }, i==s_tab ? ccColor4B{63,89,109,255} : ccColor4B{31,38,47,240},
               i==s_tab ? ccColor3B{255,255,255} : ccColor3B{198,209,219},.34f);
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
            case 2: analyses(); break;
            case 3: clicks(); break;
            case 4: heatmap(); break;
            case 5: train(); break;
            case 6: bandsPage(); break;
            case 7: modes(); break;
            case 8: options(); break;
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

    // Fixed hit targets keep neighboring actions aligned even with long names.
    void tile(CCMenu* menu, std::string const& text, float x, float y, float w, float height,
              geode::Function<void()> action, ccColor4B bg, ccColor3B ink, float scale = .36f) {
        auto face = CCNode::create();
        face->setContentSize({w,height});
        face->setAnchorPoint({.5f,.5f});
        auto fill = CCLayerColor::create(bg,w,height);
        face->addChild(fill);
        auto title = CCLabelBMFont::create(text.c_str(),"bigFont.fnt");
        title->limitLabelWidth(w-10.f,scale,.1f);
        title->setPosition({w*.5f,height*.5f+1.f});
        title->setColor(ink);
        face->addChild(title,1);
        auto item = CCMenuItemExt::createSpriteExtra(face,[action=std::move(action)](auto) mutable { action(); });
        item->setPosition({x,y});
        menu->addChild(item);
    }

    void home() {
        auto& s = state();
        auto layer = activeLayer();
        bool editor = inEditor();
        bool resume = layer && canResume(layer->m_level,s.last);
        ccColor3B const white{240,244,248}, muted{179,192,203}, mint{154,208,205};
        ccColor4B const dark{41,50,62,255}, blue{63,78,96,255};
        auto panel = [&](float x,float y,float w,float height,ccColor4B color) {
            auto n = CCLayerColor::create(color,w,height);
            n->setPosition({x,y});
            m_page->addChild(n,-1);
        };
        panel(112,12,336,240,{22,27,34,252});
        int clicks=0, perfects=0;
        double hardest=0, limit=Mod::get()->getSettingValue<double>("perfect");
        std::vector<int> counts(tiers());
        for (auto const& r:s.results) {
            if (r.stale || !shownResult(r)) continue;
            int t=tierOf(r.window);
            if (t>=0 && t<tiers()) ++counts[t];
            if (!r.down) continue;
            ++clicks;
            if (r.window<=limit) ++perfects;
            if (!hardest || r.window<hardest) hardest=r.window;
        }
        auto name = layer ? std::string(layer->m_level->m_levelName) : std::string();
        label(name.empty() ? "Current level" : name,{122,238},.44f,white,182,0);
        label(s.results.empty() ? "No analysis" : fmt::format("L* {:.2f}   Linked {:.2f}",s.lstar,s.linked),
              {438,238},.29f,mint,127,1);
        label(s.results.empty() ? "Play once or select a run in Macros" :
              fmt::format("{} clicks   /   {:.3g}f tightest   /   {} perfect",clicks,hardest,perfects),
              {122,219},.32f,muted,315,0);
        if (!s.results.empty()) {
            float step=316.f/std::max(1,tiers());
            for(int i=0; i<tiers(); ++i) {
                int t=tiers()-1-i;
                float x=122+i*step;
                auto c=tierColor(t);
                panel(x,183,step-2,25,dark);
                panel(x,206,step-2,2,{c.r,c.g,c.b,255});
                label(tierShort(t),{x+step*.5f-1,200},.24f,c,step-4);
                label(std::to_string(counts[t]),{x+step*.5f-1,189},.31f,white,step-4);
            }
        } else {
            panel(122,183,316,25,dark);
            label("Analyze a run to see its timing windows",{CX,195},.32f,muted,304);
        }
        tile(m_menu,resume?"Continue analysis":"Analyze",199,160,154,31,
            [this]{run(toggleAnalysis);},{43,97,99,255},white,.47f);
        tile(m_menu,"Replay",361,160,154,31,[this]{run(togglePlayback);},blue,white,.47f);
        label(editor?"Editor":"Inspect the run",{122,132},.29f,mint,200,0);
        if (editor) {
            tile(m_menu,"Update windows",199,111,154,24,[this]{run(reanalyze);},dark,white);
            tile(m_menu,"Undo repair",361,111,154,24,[]{restoreMacro();},dark,white);
        } else {
            tile(m_menu,"Frame Gaps",199,111,154,24,[this]{run(framegapsReplay);},dark,{203,223,232});
            tile(m_menu,"Pathfinder",361,111,154,24,[this]{run(pathfinder);},dark,{157,210,207});
        }
        label(editor?"Analysis tools":"Tools and export",{122,87},.29f,mint,200,0);
        tile(m_menu,editor?"Clicks":"Optimize",172,67,100,22,[this]{
            if(inEditor()) { s_tab=3; later(); } else run(optimizeMacro);
        },dark,white,.32f);
        tile(m_menu,"Report",280,67,100,22,[]{exportReport();},dark,white,.32f);
        tile(m_menu,editor?"Bands":"Record video",388,67,100,22,[this]{
            if(inEditor()) { s_tab=6; later(); } else run(recordVideo);
        },dark,white,.32f);
        panel(122,47,316,1,{64,75,89,255});
        tile(m_menu,editor?"Macros":"Quick check",199,31,154,20,[this]{
            if(inEditor()) { s_tab=1; later(); } else run(quickAnalysis);
        },dark,muted,.30f);
        tile(m_menu,"Geode settings",361,31,154,20,[]{openSettingsPopup(Mod::get());},dark,muted,.30f);
    }

    void refreshMacros() {
        if (m_scanning) return;
        m_scanning = true;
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
        auto input = TextInput::create(400.f, "Search macros...");
        input->setScale(0.75f);
        input->setPosition({CX, 238.f});
        input->setString(m_query);
        input->setCallback([this](std::string const& text) {
            m_query = text;
            m_macroPage = 0;
            // solo las filas: el buscador no se reconstruye mientras escribis
            Loader::get()->queueInMainThread([self = Ref(this)] { if (s_tab == 1) self->drawRows(); });
        });
        m_page->addChild(input, 3);
        m_rows = nullptr;
        drawRows();
    }

    void drawRows() {
        if (m_rows) m_rows->removeFromParent();
        m_rows = CCNode::create();
        m_page->addChild(m_rows);
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_rows->addChild(menu, 2);
        auto text = [this](std::string const& value, CCPoint pos, float scale, ccColor3B color, float width,
                           char const* font = "bigFont.fnt") {
            auto l = CCLabelBMFont::create(value.c_str(), font);
            l->limitLabelWidth(width, scale, 0.05f);
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition(pos);
            l->setColor(color);
            m_rows->addChild(l, 1);
            return l;
        };
        auto lower = [](std::string v) {
            for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return v;
        };
        std::vector<size_t> shown;
        for (size_t i = 0; i < m_macros.size(); ++i)
            if (lower(m_macros[i].name + " " + m_macros[i].source).find(lower(m_query)) != std::string::npos) shown.push_back(i);
        size_t pages = std::max<size_t>(1, (shown.size() + MACRO_ROWS - 1) / MACRO_ROWS);
        m_macroPage = std::min(m_macroPage, pages - 1);
        for (size_t row = 0; row < MACRO_ROWS && m_macroPage * MACRO_ROWS + row < shown.size(); ++row) {
            size_t i = shown[m_macroPage * MACRO_ROWS + row];
            auto const& f = m_macros[i];
            float y = 207.f - row * 34.f;
            bool used = utf(f.path) == m_inUse;
            auto back = CCLayerColor::create({0, 0, 0, static_cast<GLubyte>(used ? 130 : 70)}, 328.f, 32.f);
            back->setPosition({116.f, y - 16.f});
            m_rows->addChild(back);
            auto name = utf(f.path.stem());
            if (name.ends_with(".gdr") || name.ends_with(".mhr")) name.resize(name.size() - 4);
            text(name, {122.f, y + 7.f}, 0.42f, {240,244,248}, 250.f);
            auto badge = CCLayerColor::create({61,71,86, 255}, 32.f, 11.f);
            badge->setPosition({122.f, y - 13.f});
            m_rows->addChild(badge);
            auto type = text(f.type, {138.f, y - 7.5f}, 0.25f, {240,244,248}, 28.f);
            type->setAnchorPoint({0.5f, 0.5f});
            text(fmt::format("{}  -  {}  -  {}", f.source, f.date,
                f.size < 1024 ? std::string("<1 KB") : fmt::format("{} KB", f.size / 1024)),
                {160.f, y - 7.f}, 0.5f, {169,179,191}, 215.f, "chatFont.fnt");
            button(menu, used ? "In use" : "Load", {415.f, y}, 48.f, [this, i] {
                if (i < m_macros.size() && useMacro(m_macros[i].path)) m_inUse = utf(m_macros[i].path);
                later();
            }, used ? "GJ_button_04.png" : "GJ_button_01.png");
        }
        text(m_scanning ? std::string("Searching...") : fmt::format("{} macros", shown.size()),
            {118.f, 27.f}, 0.55f, {169,179,191}, 55.f, "chatFont.fnt");
        button(menu, "<", {188.f, 27.f}, 22.f, [this] { if (m_macroPage) --m_macroPage; later(); });
        text(fmt::format("{}/{}", m_macroPage + 1, pages), {204.f, 27.f}, 0.32f, {240,244,248}, 30.f);
        button(menu, ">", {248.f, 27.f}, 22.f, [this] { ++m_macroPage; later(); });
        button(menu, "Refresh", {292.f, 27.f}, 48.f, [this] { refreshMacros(); later(); }, "GJ_button_04.png");
        button(menu, "Mine", {344.f, 27.f}, 40.f, [this] { forgetImport(); m_inUse.clear(); later(); }, "GJ_button_04.png");
        button(menu, "Analyze", {408.f, 27.f}, 70.f, [this] {
            if (m_inUse.empty()) return Notification::create("Load a macro first", NotificationIcon::Info)->show();
            run(toggleAnalysis);
        });
    }

    void clicks() {
        auto list = state().results;
        std::erase_if(list, [](Result const& r) { return !r.valid(); });
        if (list.empty()) { label("Analyze the level first", {CX, 135.f}, 0.45f); return; }
        if (m_byDifficulty) std::stable_sort(list.begin(), list.end(),
            [](Result const& a, Result const& b) { return a.window < b.window; });
        constexpr size_t ROWS = 6;
        size_t pages = (list.size() + ROWS - 1) / ROWS;
        m_clickPage = std::min(m_clickPage, pages - 1);
        label("Route = path changes    Keep = hold prior    Hold = tap fails    Length = tap changes path", {CX, 242.f}, 0.3f, {183,201,214});
        float const x[] = {140.f, 190.f, 245.f, 300.f, 345.f, 405.f};
        char const* head[] = {"At", "Input", "Window", "Early", "Late", "Check"};
        for (int c = 0; c < 6; ++c) label(head[c], {x[c], 222.f}, 0.32f, {157,210,207}, 50.f);
        for (size_t row = 0; row < ROWS; ++row) {
            size_t i = m_clickPage * ROWS + row;
            if (i >= list.size()) break;
            auto const& r = list[i];
            float y = 200.f - row * 26.f;
            auto color = tierColor(tierOf(r.window));
            std::string note = r.classification();
            std::string detail = r.shift != 0 ? fmt::format("Moved {:+.3g}f", r.shift) : r.chainLo >= 0
                ? fmt::format("Next {:.3g}-{:.3g}f", r.chainLo, r.chainHi) : "";
            if (!r.stale && !detail.empty())
                label(detail, {284.f, y-10.f}, .23f, {183,201,214}, 145.f);
            auto traits = r.traits();
            if (!traits.empty()) label(traits, {400.f,y-10.f}, .25f, {155,216,195}, 82.f);
            std::string cells[] = {fmt::format("{:.1f}%", state().end > 0 ? r.time * 100.0 / state().end : 0.0),
                std::string(r.down ? "press" : "release") + (r.p1 ? "" : " P2"),
                (r.fine ? fmt::format("{:.2f}", r.window) : fmt::format("{:.3g}", r.window)) + r.tag + "f", fmt::format("{:.3g}", r.early),
                fmt::format("{:.3g}", r.late), note};
            for (int c = 0; c < 6; ++c) label(cells[c], {x[c], y}, 0.3f, color, c == 5 ? 70.f : 48.f);
        }
        button(m_menu, "<", {130.f, 30.f}, 26.f, [this] { if (m_clickPage) --m_clickPage; later(); });
        label(fmt::format("{}/{}", m_clickPage + 1, pages), {170.f, 30.f}, 0.32f, {240,244,248}, 40.f);
        button(m_menu, ">", {210.f, 30.f}, 26.f, [this] { ++m_clickPage; later(); });
        button(m_menu, m_byDifficulty ? "Sort: hardest" : "Sort: order", {370.f, 30.f}, 120.f,
            [this] { m_byDifficulty = !m_byDifficulty; m_clickPage = 0; later(); }, "GJ_button_04.png");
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
            label("(each click needs at least 5 tries)", {CX, 120.f}, 0.35f, {183,201,214});
            return;
        }
        double bias = sum / samples;
        label(fmt::format("You click {:.2f}f {} on average", std::abs(bias), bias > 0 ? "late" : "early"), {CX, 232.f}, 0.45f);
        label(fmt::format("About {:.0f} attempts to pass {} tracked clicks", std::min(1.0 / all, 1e12), rows.size()),
            {CX, 205.f}, 0.35f, {183,201,214});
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

    // dificultad por modo de juego
    void modes() {
        char const* names[] = {"Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing"};
        struct Sum { int count = 0, perfect = 0; double total = 0, min = 1e9; } sum[8];
        double limit = Mod::get()->getSettingValue<double>("perfect");
        for (auto const& r : state().results) {
            if (!r.down || r.stale || !r.valid() || r.mode < 0 || r.mode > 7) continue;
            auto& m = sum[r.mode];
            ++m.count;
            m.total += r.window;
            m.min = std::min(m.min, r.window);
            if (r.tag!="+" && r.window <= limit) ++m.perfect;
        }
        float const x[] = {143.f, 195.f, 251.f, 314.f, 396.f};
        std::string head[] = {"Mode", "Clicks", "Average", "Hardest", fmt::format("<={}F windows",limit)};
        label(fmt::format("Frame perfect limit in Window Search  -  {} frames or fewer",limit),
              {CX,25.f},.29f,{179,192,203},312.f);
        for (int c = 0; c < 5; ++c) label(head[c], {x[c], 232.f}, 0.33f, {157,210,207}, c==4 ? 97.f : 51.f);
        int row = 0;
        for (int i = 0; i < 8; ++i) {
            auto const& m = sum[i];
            if (!m.count) continue;
            float y = 208.f - row++ * 22.f;
            auto color = tierColor(tierOf(m.total / m.count));
            std::string cells[] = {names[i], std::to_string(m.count), fmt::format("{:.2f}f", m.total / m.count),
                fmt::format("{:.3g}f", m.min), std::to_string(m.perfect)};
            for (int c = 0; c < 5; ++c) label(cells[c], {x[c], y}, 0.38f, color, 58.f);
        }
        if (!row) label("Analyze the level first", {CX, 135.f}, 0.45f);
    }

    void analyses() {
        auto list = listAnalyses();
        if (list.empty()) return (void) label("Finished analyses show up here", {CX, 135.f}, 0.45f);
        constexpr size_t ROWS = 7;
        size_t pages = (list.size() + ROWS - 1) / ROWS;
        m_analysisPage = std::min(m_analysisPage, pages - 1);
        label("Load one into this level (or a copy of it)", {CX, 240.f}, 0.33f, {183,201,214});
        for (size_t row = 0; row < ROWS && m_analysisPage * ROWS + row < list.size(); ++row) {
            auto path = list[m_analysisPage * ROWS + row];
            auto name = utf(path.stem());
            if (auto cut = name.rfind(' '); cut != std::string::npos) name.resize(cut); // sin la marca de tiempo
            float y = 214.f - row * 25.f;
            label(fmt::format("{}. {}", m_analysisPage * ROWS + row + 1, name), {122.f, y}, 0.4f, {240,244,248}, 250.f, 0.f);
            button(m_menu, "Load", {415.f, y}, 48.f, [path] {
                Notification::create(useAnalysis(path) ? "Analysis loaded" : "Could not load it", NotificationIcon::Info)->show();
            });
        }
        button(m_menu, "<", {240.f, 28.f}, 26.f, [this] { if (m_analysisPage) --m_analysisPage; later(); });
        label(fmt::format("{}/{}", m_analysisPage + 1, pages), {CX, 28.f}, 0.32f);
        button(m_menu, ">", {320.f, 28.f}, 26.f, [this] { ++m_analysisPage; later(); });
    }

    void changed() { saveBands(); state().markersDirty = true; later(); }

    void bandsPage() {
        label("Color", {130.f, 240.f}, 0.3f);
        label("Name", {185.f, 240.f}, 0.3f);
        label("From", {260.f, 240.f}, 0.3f);
        label("To", {340.f, 240.f}, 0.3f);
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
            pick->setPosition({130.f, y});
            m_menu->addChild(pick);
            auto name = TextInput::create(110.f, tierShort(i).c_str());
            name->setScale(0.5f);
            name->setPosition({185.f, y});
            name->setMaxCharCount(10);
            name->setFilter("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ <>=+-.");
            name->setString(bands()[i].name);
            name->setCallback([i](std::string const& text) { // sin reconstruir mientras escribis
                if (i >= tiers()) return;
                bands()[i].name = text;
                saveBands();
            });
            m_page->addChild(name, 3);
            for (int side = 0; side < 2; ++side) {
                float x = side ? 340.f : 260.f;
                auto value = side ? bands()[i].hi : bands()[i].lo;
                auto move = [this, i, side](double d) {
                    auto& v = side ? bands()[i].hi : bands()[i].lo;
                    v = std::clamp((v >= 999 ? 13.0 : v) + d, 0.0, 999.0);
                    changed();
                };
                button(m_menu, "-", {x - 26.f, y}, 13.f, [move] { move(-0.5); });
                label(value >= 999 ? std::string("max") : fmt::format("{:g}", value), {x, y}, 0.32f, tierColor(i), 30.f);
                button(m_menu, "+", {x + 26.f, y}, 13.f, [move] { move(0.5); });
            }
            button(m_menu, bands()[i].on ? "On" : "Off", {385.f, y}, 30.f, [this, i] { bands()[i].on = !bands()[i].on; changed(); },
                bands()[i].on ? "GJ_button_01.png" : "GJ_button_06.png");
            button(m_menu, "X", {430.f, y}, 16.f, [this, i] {
                if (tiers() > 1) bands().erase(bands().begin() + i);
                changed();
            }, "GJ_button_06.png");
        }
        button(m_menu, "Add band", {220.f, 24.f}, 80.f, [this] {
            if (tiers() < 12) bands().push_back({12, 14, {240,244,248}, true, ""});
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
        std::vector<size_t> sections{0};
        for (size_t i = 1; i < std::size(OPTIONS); ++i)
            if (std::string_view(OPTIONS[i].section) != OPTIONS[i-1].section) sections.push_back(i);
        size_t pages = sections.size();
        sections.push_back(std::size(OPTIONS));
        if (m_categories) {
            label("Choose a settings category", {CX, 235.f}, .39f, {157,210,207});
            for (size_t k = 0; k < pages; ++k) {
                float x = k % 2 == 0 ? 199.f : 361.f;
                float y = 205.f - 31.f * static_cast<float>(k / 2);
                button(m_menu, OPTIONS[sections[k]].section, {x,y}, 150.f, [this,k] {
                    m_optPage = k;
                    m_categories = false;
                    later();
                }, k < 4 ? "GJ_button_01.png" : "GJ_button_04.png");
            }
            label("Tap ! next to a setting for help", {CX, 24.f}, .3f, {186,209,214});
            return;
        }
        m_optPage = std::min(m_optPage, pages - 1);
        label(OPTIONS[sections[m_optPage]].section, {CX,235.f}, .42f, {157,210,207});
        for (size_t i = sections[m_optPage]; i < sections[m_optPage+1]; ++i) {
            Opt const& o = OPTIONS[i];
            float y = 207.f - static_cast<float>(i - sections[m_optPage]) * 24.f;
            label(o.label, {120.f, y}, 0.33f, {240,244,248}, 170.f, 0.f);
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
                label(value, {370.f, y}, 0.35f, {183,220,223}, 44.f);
                button(m_menu, "+", {405.f, y}, 20.f, [this, &o] { change(o, 1); });
            }
        }
        button(m_menu, "<", {193.f, 28.f}, 30.f, [this, pages] { m_optPage = (m_optPage + pages - 1) % pages; later(); });
        button(m_menu, "Categories", {CX, 28.f}, 86.f, [this] { m_categories = true; later(); }, "GJ_button_04.png");
        button(m_menu, ">", {367.f, 28.f}, 30.f, [this, pages] { m_optPage = (m_optPage + 1) % pages; later(); });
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
