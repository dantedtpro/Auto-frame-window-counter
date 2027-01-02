#include "Forecast.hpp"
#include <thread>
#include "Learning.hpp"
#include "Session.hpp"
#include "DeepProfile.hpp"
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/cocos.hpp>
#include <algorithm>
#include <cstdlib>
#include <ctime>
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
    std::filesystem::path m_picked;
    float m_scanDelay=0;
    bool m_rescan=false,m_focusPicked=false;
    CCNode* m_rows = nullptr;
    size_t m_macroPage = 0, m_optPage = 0, m_clickPage = 0;
    size_t m_analysisPage = 0, m_bandPage=0, m_optRow=0;
    bool m_tools=false, m_pending=false, m_closed=false;
    std::string m_destination;
    void divider(float y) {
        auto line=CCLayerColor::create({255,255,255,42},304.f,1.f);
        line->setPosition({128.f,y});
        m_page->addChild(line);
    }

    CCMenuItemSpriteExtra* button(CCMenu* menu, std::string const& text, CCPoint pos, float maxWidth,
                                  geode::Function<void()> action, char const* texture = "GJ_button_01.png") {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", texture, 0.8f);
        sprite->setScale(std::min({0.60f, maxWidth / sprite->getContentWidth(), 21.f / sprite->getContentHeight()}));
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [action = std::move(action)](auto) mutable { action(); });
        item->setPosition(pos);
        menu->addChild(item);
        return item;
    }

    CCLabelBMFont* label(std::string const& text, CCPoint pos, float scale, ccColor3B color = {255,255,255},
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
        if (!Popup::init(460.f, 290.f, "GJ_square01.png")) return false;
        auto win=CCDirector::get()->getWinSize();
        float fit=std::min({1.f,(win.width-24.f)/460.f,(win.height-22.f)/290.f});
        if(fit<1.f && fit>0.f) m_mainLayer->setScale(fit);
        m_resume = std::move(resume);
        this->setTitle("Auto Frame Window");
        if (auto logo = CCSprite::create("afw-button.png"_spr)) {
            logo->setScale(34.f / logo->getContentWidth());
            logo->setPosition({58.f, 265.f});
            m_mainLayer->addChild(logo);
        }
        auto panel = cocos2d::extension::CCScale9Sprite::create("square02_001.png");
        panel->setContentSize({336.f,240.f});
        panel->setColor({0,0,0});
        panel->setOpacity(92);
        panel->setPosition({CX,132.f});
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
        for (int i=0;i<9;++i) {
            nativeButton(m_tabs,names[i],58.f,232.f-i*26.f,86.f,20.f,
                [this,i]{s_tab=i; m_tools=false; m_categories=true; m_destination.clear(); later();},
                i==s_tab?"GJ_button_01.png":"GJ_button_04.png",.35f);
        }
    }

    // rebuild next frame, so a button is never deleted while it runs
    void later() {
        if(m_closed || m_pending)return;
        m_pending=true;
        Loader::get()->queueInMainThread([self = Ref(this)] {
            self->m_pending=false;
            if(self->m_closed || !self->getParent())return;
            self->drawTabs();self->rebuild();
        });
    }

    void rebuild() {
        if(s_tab!=5){cancelModel();m_model.reset();m_view=0;m_probPage=0;}
        m_rows=nullptr;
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

    void nativeButton(CCMenu* menu, std::string const& text, float x, float y,
                      float width,float height,geode::Function<void()> action,
                      char const* texture,float scale) {
        auto face=cocos2d::extension::CCScale9Sprite::create(texture);
        face->setContentSize({width*2,height*2});
        face->setScale(.5f);
        auto title=CCLabelBMFont::create(text.c_str(),"bigFont.fnt");
        title->limitLabelWidth(width*2-20.f,scale*2,.2f);
        title->setPosition({width,height+1.f});
        face->addChild(title,1);
        auto item=CCMenuItemExt::createSpriteExtra(face,[action=std::move(action)](auto) mutable {action();});
        item->setPosition({x,y});
        menu->addChild(item);
    }

    void home() {
        auto& s = state();
        auto layer = activeLayer();
        bool editor = inEditor();
        bool resume = layer && canResume(layer->m_level,s.last);
        ccColor3B const white{255,255,255}, gold{255,225,125};
        constexpr auto green="GJ_button_01.png";
        constexpr auto blue="GJ_button_04.png";
        constexpr auto brown="GJ_button_02.png";
        int clicks=0, perfects=0;
        double hardest=0, limit=Mod::get()->getSettingValue<double>("perfect");
        std::vector<int> counts(tiers());
        for (auto const& r:s.results) {
            if (r.stale || !shownResult(r)) continue;
            int t=tierOf(r.window);
            if (t>=0 && t<tiers()) ++counts[t];
            if (!r.down) continue;
            ++clicks;
            if (r.tag!="+" && r.window<=limit) ++perfects;
            if (!hardest || r.window<hardest) hardest=r.window;
        }
        auto name = layer ? std::string(layer->m_level->m_levelName) : std::string();
        label(name.empty()?"Current level":name,{CX,232},.58f,white,304,.5f,"goldFont.fnt");
        if (!s.results.empty()) {
            label(clicks?fmt::format("{} clicks   /   {:.3g}f tightest   /   {} perfect",clicks,hardest,perfects):
                "No measured clicks",{CX,211},.33f,white,305);
            float step=310.f/std::max(1,tiers());
            for(int i=0;i<tiers();++i) {
                int t=tiers()-1-i;
                float x=125+(i+.5f)*step;
                label(tierShort(t),{x,194},.25f,tierColor(t),step-2);
                label(std::to_string(counts[t]),{x,181},.34f,white,step-2);
            }
            label(fmt::format("L* {:.2f}     Linked {:.2f}",s.lstar,s.linked),{CX,165},.29f,gold);
        } else {
            label(s.last.inputs.empty()?"Play the level or choose a macro.":"Ready to analyze your run.",
                {CX,198},.38f,white,300);
            label("Frame windows will appear here.",{CX,179},.31f,gold);
        }
        divider(152);
        if(!m_tools) {
            nativeButton(m_menu,resume?"Continue":"Analyze",202,128,142,30,[this]{run(toggleAnalysis);},green,.47f);
            nativeButton(m_menu,"Replay",358,128,142,30,[this]{run(togglePlayback);},blue,.46f);
            nativeButton(m_menu,editor?"Update windows":"Analyze gaps only",202,88,142,27,[this]{
                if(inEditor()) run(reanalyze); else run(analyzeGaps);
            },blue,.36f);
            nativeButton(m_menu,editor?"Clicks":"Play Frame Gaps",358,88,142,27,[this]{
                if(inEditor()){s_tab=3;later();} else run(framegapsReplay);
            },blue,.36f);
            divider(65);
            nativeButton(m_menu,editor?"Undo repair":"Pathfinder",202,41,142,26,[this]{
                if(inEditor()) restoreMacro(); else run(pathfinder);
            },editor?"GJ_button_06.png":brown,.40f);
            nativeButton(m_menu,"More tools",358,41,142,26,[this]{m_tools=true;later();},blue,.38f);
        } else {
            nativeButton(m_menu,editor?"Macros":"Quick check",202,128,142,27,[this]{
                if(inEditor()){s_tab=1;later();} else run(quickAnalysis);
            },blue,.4f);
            nativeButton(m_menu,editor?"Bands":"Optimize",358,128,142,27,[this]{
                if(inEditor()){s_tab=6;later();} else run(optimizeMacro);
            },brown,.4f);
            nativeButton(m_menu,"Export report",202,88,142,27,[]{exportReport();},blue,.38f);
            if(!editor)nativeButton(m_menu,"Record video",358,88,142,27,[this]{run(recordVideo);},blue,.38f);
            divider(65);
            nativeButton(m_menu,"Back",202,41,142,26,[this]{m_tools=false;later();},blue,.4f);
            nativeButton(m_menu,"Mod settings",358,41,142,26,[]{openSettingsPopup(Mod::get());},blue,.38f);
        }
    }

    void refreshMacros(bool background=false) {
        if(!background)m_macroPage=0;
        if(m_scanning){if(!background)m_rescan=true;return;}
        m_scanning=true;
        scanMacros([self=Ref(this)](std::vector<FoundMacro> found){
            self->m_scanning=false;
            self->m_scanDelay=3.f;
            if(self->m_closed || !self->getParent())return;
            if(self->m_rescan){
                self->m_rescan=false;
                self->refreshMacros();
                return;
            }
            bool changed=!self->m_scanned || self->m_macros!=found;
            self->m_scanned=true;
            if(changed)self->m_macros=std::move(found);
            if(self->m_focusPicked){
                self->m_focusPicked=false;
                auto i=std::find_if(self->m_macros.begin(),self->m_macros.end(),
                    [&](auto const& entry){return entry.path==self->m_picked;});
                if(i!=self->m_macros.end() && self->m_query.empty())
                    self->m_macroPage=size_t(i-self->m_macros.begin())/MACRO_ROWS;
                changed=true;
            }
            if(s_tab==1 && self->m_rows && changed)self->drawRows();
        },m_picked);
    }

    void macros() {
        this->scheduleUpdate();
        if (!m_scanned && !m_scanning) refreshMacros();
        auto input = TextInput::create(320.f, "Search macros...");
        input->setScale(0.75f);
        input->setPosition({240.f, 238.f});
        button(m_menu,"Browse",{404.f,238.f},68.f,[this]{
            auto path=browseMacro();
            if(path.empty() || m_closed || !getParent() || !useMacro(path))return;
            m_focusPicked=true;m_picked=path;m_inUse=utf(path);m_query.clear();
            refreshMacros();later();
        },"GJ_button_02.png");
        input->setString(m_query);
        input->setCallback([this](std::string const& text) {
            m_query = text;
            m_macroPage = 0;
            // solo las filas: el buscador no se reconstruye mientras escribis
            Loader::get()->queueInMainThread([self = Ref(this)] { if (!self->m_closed && self->m_rows && s_tab == 1) self->drawRows(); });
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
        auto query=lower(m_query);
        std::vector<size_t> shown;
        for (size_t i = 0; i < m_macros.size(); ++i)
            if (lower(m_macros[i].name + " " + m_macros[i].source).find(query) != std::string::npos) shown.push_back(i);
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
            text(name, {122.f, y + 7.f}, 0.42f, {255,255,255}, 250.f);
            auto badge = CCLayerColor::create({68,39,22, 215}, 32.f, 11.f);
            badge->setPosition({122.f, y - 13.f});
            m_rows->addChild(badge);
            auto type = text(f.type, {138.f, y - 7.5f}, 0.25f, {255,255,255}, 28.f);
            type->setAnchorPoint({0.5f, 0.5f});
            text(fmt::format("{}  -  {}  -  {}", f.source, f.date,
                f.size < 1024 ? std::string("<1 KB") : fmt::format("{} KB", f.size / 1024)),
                {160.f, y - 7.f}, 0.5f, {169,179,191}, 215.f, "chatFont.fnt");
            button(menu, used ? "In use" : "Load", {415.f, y}, 48.f, [this,path=f.path] {
                if (useMacro(path)) m_inUse=utf(path);
                later();
            }, used ? "GJ_button_04.png" : "GJ_button_01.png");
        }
        text(m_scanning && !m_scanned ? std::string("Searching...") : fmt::format("{} macros", shown.size()),
            {118.f, 27.f}, 0.55f, {169,179,191}, 55.f, "chatFont.fnt");
        button(menu, "<", {188.f, 27.f}, 22.f, [this] { if (m_macroPage) --m_macroPage; later(); });
        text(fmt::format("{}/{}", m_macroPage + 1, pages), {204.f, 27.f}, 0.32f, {255,255,255}, 30.f);
        button(menu, ">", {248.f, 27.f}, 22.f, [this] { ++m_macroPage; later(); });
        button(menu, "Refresh", {292.f, 27.f}, 48.f, [this] { refreshMacros(); later(); }, "GJ_button_04.png");
        button(menu, "Unload", {344.f, 27.f}, 44.f, [this] { forgetImport(); m_inUse.clear(); later(); }, "GJ_button_06.png");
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
        label(inEditor()?"Select Nerf beside a press to set its target window":"Route = path changes    Keep = hold prior    Hold = tap fails    Length = tap changes path", {CX, 242.f}, 0.3f, {245,235,215});
        float const x[] = {140.f, 190.f, 245.f, 300.f, 345.f, 405.f};
        char const* head[] = {"At", "Input", "Window", "Early", "Late", "Check"};
        for (int c = 0; c < 6; ++c) label(inEditor() && c==5?"Smart Nerf":head[c], {x[c], 222.f}, 0.32f, {255,225,125}, 50.f);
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
                label(detail, {284.f, y-10.f}, .23f, {245,235,215}, 145.f);
            auto traits = r.traits();
            if (!inEditor() && !traits.empty()) label(traits, {400.f,y-10.f}, .25f, {155,216,195}, 82.f);
            std::string cells[] = {fmt::format("{:.1f}%", state().end > 0 ? r.time * 100.0 / state().end : 0.0),
                std::string(r.button==2?"Left ":r.button==3?"Right ":"") + (r.down?"press":"release") + (r.p1?"":" P2"),
                (r.fine ? fmt::format("{:.2f}", r.window) : fmt::format("{:.3g}", r.window)) + r.tag + "f", fmt::format("{:.3g}", r.early),
                fmt::format("{:.3g}", r.late), note};
            if(inEditor() && r.stale) label("Outdated",{400.f,y},.27f,{230,183,120},60.f);
            else if(inEditor() && r.down)
                button(m_menu,"Nerf",{400.f,y},49.f,[this,r]{openSmartNerf(r,[self=Ref(this)]{self->later();});});
            for (int c = 0; c < (inEditor()?5:6); ++c) label(cells[c], {x[c], y}, 0.3f, color, c == 5 ? 70.f : 48.f);
        }
        button(m_menu, "<", {130.f, 30.f}, 26.f, [this] { if (m_clickPage) --m_clickPage; later(); });
        label(fmt::format("{}/{}", m_clickPage + 1, pages), {170.f, 30.f}, 0.32f, {255,255,255}, 40.f);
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

    struct Task {
        std::atomic<bool> cancel=false,done=false;
        std::shared_ptr<skill::Report> result;
        std::vector<std::size_t> order;
        skill::Forecast forecast;
    };
    std::shared_ptr<Task> m_task;
    skill::Forecast m_forecast;
    uint64_t m_epoch=0,m_generation=0;
    bool trainProfileChanged() const {
        return m_epoch!=state().skillEpoch || m_generation!=profileGeneration();
    }
    std::shared_ptr<skill::Report> m_model;
    std::vector<std::size_t> m_personal;
    int m_view=0;
    std::size_t m_probPage=0;
    void cancelModel() {
        if(m_task)m_task->cancel=true;
        m_task.reset();
        this->unscheduleUpdate();
    }
    void onExit() override {
        m_closed=true;
        cancelModel();
        Popup::onExit();
    }
    void update(float dt) override {
        if(s_tab==1 && !m_closed){
            if(!m_scanning && (m_scanDelay-=dt)<=0)refreshMacros(true);
            return;
        }
        if((m_task || m_model) && trainProfileChanged()) {
            cancelModel();m_model.reset();m_probPage=0;later();return;
        }
        if(m_model)return;
        if(!m_task) {
            if(s_tab==5 && learningProfileReady()) {
                this->unscheduleUpdate();
                later();
            }
            return;
        }
        if(!m_task->done.load())return;
        m_forecast=std::move(m_task->forecast);
        m_personal=std::move(m_task->order);
        m_model=m_task->result;
        m_task.reset();
        if(!m_model) {
            Notification::create("Could not estimate this analysis",NotificationIcon::Error)->show();
            s_tab=0;
        }
        later();
    }
    void startModel() {
        auto const& s=state();
        std::vector<skill::Edge> data;
        m_personal.clear();m_epoch=s.skillEpoch;m_generation=profileGeneration();
        bool full=!s.cutRun && s.analyzed.completed && s.analyzed.end>0 && !s.mapsOutdated;
        auto end=std::max(1,s.analyzed.end>0?s.analyzed.end:s.end);
        for(std::size_t i=0;i<s.results.size();++i) {
            auto const& r=s.results[i];
            if(r.tag=="skip" || (r.extra && !r.routeChanged && !r.holdChanged))continue;
            if(!std::isfinite(r.time) || r.mode<0 || r.mode>7 || r.button<1 || r.button>3) {
                full=false;continue;
            }
            double percent=std::clamp(r.time*100./end,0.,100.);
            int section=0;while(section<4 && percent>=skill::bounds[section+1])++section;
            data.push_back({r.time,(r.p1?0:3)+r.button-1,r.mode,section,r.down,
                r.valid() && !r.stale && r.tag!="roto" && !s.mapsOutdated,r.personal,double(end),r.sharedDual});
            m_personal.push_back(i);
        }
        // A report with missing flight releases cannot establish full-run odds.
        for(auto const& e:s.analyzed.inputs) {
            if(e.practiceSeam)continue;
            if(!e.down && !e.hold && !e.fly && e.mode!=1 && e.mode!=4 && e.mode!=5 && e.mode!=7)continue;
            auto it=std::lower_bound(s.results.begin(),s.results.end(),e.time,
                [](auto const& r,double time){return r.time<time;});
            bool found=false;
            for(;it!=s.results.end() && it->time==e.time;++it)
                if(it->button==e.button && it->p1==e.p1 && it->down==e.down) {
                    found=e.down || (it->tag!="skip" && (!it->extra || it->routeChanged || it->holdChanged));
                    break;
                }
            if(!found) {
                full=false;
                if(e.mode>=0 && e.mode<8 && e.button>=1 && e.button<=3) {
                    int section=0;
                    while(section<4 && e.time*100./end>=skill::bounds[section+1])++section;
                    data.push_back({e.time,(e.p1?0:3)+e.button-1,e.mode,section,e.down,false,{}});
                    m_personal.push_back(s.results.size());
                }
            }
        }
        m_task=std::make_shared<Task>();
        m_task->order=std::move(m_personal);
        try {
        std::thread([job=m_task,events=std::move(data),full,history=recentAttempts()]() mutable {
            try {
                // Missing inputs were appended. Restore chronological order
                // for both the conditional model and the displayed indices.
                auto byTime=[](auto& a,auto& b){return a.time<b.time;};
                if(!std::is_sorted(events.begin(),events.end(),byTime)) {
                    std::vector<std::size_t> ix;
                    ix.reserve(events.size());
                    for(std::size_t i=0;i<events.size();++i)ix.push_back(i);
                    std::stable_sort(ix.begin(),ix.end(),[&](auto a,auto b){return byTime(events[a],events[b]);});
                    auto ids=job->order;
                    std::vector<skill::Edge> sorted;
                    sorted.reserve(events.size());
                    for(auto i:ix){job->order[sorted.size()]=ids[i];sorted.push_back(std::move(events[i]));}
                    events.swap(sorted);
                }
                job->result=skill::simulate(events,full,job->cancel);
                if(job->result)job->forecast=skill::forecast(events,history,job->cancel);
            }
            catch(...) {job->result.reset();}
            job->done=true;
        }).detach();
        } catch(...) {
            // Use the same error path if the OS cannot start a worker.
            m_task->done=true;
        }
        this->scheduleUpdate();
    }
    static std::string odds(skill::Group const& g) {
        if(!g.total)return "No inputs";
        if(!g.enough())return "Not enough data";
        if(!g.hits)return "No simulated passes";
        if(g.hits*100<skill::variants)return "<1%";
        if(g.hits*100>99*skill::variants)return ">99%";
        return fmt::format("{:.0f}%",100.*g.hits/skill::variants);
    }
    void train() {
        if((m_model || m_task) && trainProfileChanged()){cancelModel();m_model.reset();m_probPage=0;}
        label(m_view==4?"Death Forecast":"Train Odds",{CX,232.f},.48f);
        label(learningStatus(),{CX,210.f},.28f,{185,220,245});
        if(state().results.empty() || state().temporary || inEditor()) {
            label("Open a saved analysis in play mode",{CX,140.f},.38f);
            return;
        }
        if(state().mapsOutdated) {
            label("Level changed. Run a new analysis.",{CX,140.f},.36f);
            return;
        }
        if(!m_model && !m_task && !learningProfileReady()) {
            label("Loading your attempts...",{CX,144.f},.39f);
            this->scheduleUpdate();
            return;
        }
        if(!m_model) {
            if(!m_task)startModel();
            label("Sampling timing patterns...",{CX,144.f},.39f);
            button(m_menu,"Cancel",{CX,98.f},84.f,[this]{cancelModel();s_tab=0;later();},"GJ_button_06.png");
            return;
        }
        auto& r=*m_model;
        char const* views[]={"Level","Sections","Modes","Inputs","Forecast"};
        for(int i=0;i<5;++i)button(m_menu,views[i],{CX-136.f+68.f*i,184.f},64.f,
            [this,i]{m_view=i;m_probPage=0;later();},m_view==i?"GJ_button_01.png":"GJ_button_04.png");
        if(m_view==4)return showForecast();
        if(std::none_of(state().results.begin(),state().results.end(),[](auto const& row){
            return !row.stale && !row.personal.main.ok.empty();
        })) {
            label("Timing windows unavailable",{CX,134.f},.40f);
            label("Re-analyze to measure input windows",{CX,104.f},.32f);
            label("Old averages cannot recover missing death ticks",{CX,78.f},.27f);
            return;
        }
        auto& all=r.all;
        if(!m_view) {
            bool known=r.complete && all.enough() && !m_forecast.unlinked;
            label(known?"Level estimate   "+odds(all):"Level estimate unavailable",{CX,151.f},.41f);
            std::string attempts=m_forecast.unlinked?"Some deaths lack a measured input":
                "Need full coverage and paired attempts";
            if(known) attempts=all.hits>=10?fmt::format("About {:.0f} attempts per clear",double(skill::variants)/all.hits):
                "Too few simulated clears to estimate attempts";
            label(attempts,{CX,127.f},.33f,{255,229,172});
            label(fmt::format("{} / {} inputs with enough samples",all.ready,all.total),{CX,104.f},.32f);
            label("8+ tries, 5+ timed, 4+ paired per step",{CX,81.f},.32f);
            label("Include flight releases and a full analysis",{CX,60.f},.29f);
            label(m_forecast.legacy?"Legacy data may lack death ticks or objects":"Your timings   /   2048 statistical runs",{CX,34.f},.28f,{185,220,245});
            return;
        }
        char const* modes[]={"Cube","Ship","Ball","UFO","Wave","Robot","Spider","Swing"};
        std::vector<std::size_t> rows;
        if(m_view==1) for(int i=0;i<5;++i) rows.push_back(i);
        if(m_view==2) for(int i=0;i<8;++i) {if(r.modes[i].total)rows.push_back(i);}
        if(m_view==3) for(std::size_t i=0;i<r.clicks.size();++i)rows.push_back(i);
        auto pages=std::max<std::size_t>(1,(rows.size()+4)/5);
        m_probPage=std::min(m_probPage,pages-1);
        label(m_view==1?"Macro time, not GD progress   /   pass estimate":"Pass   /   bias and spread in ticks",{CX,157.f},.29f,{185,220,245});
        for(std::size_t k=0;k<5 && k+5*m_probPage<rows.size();++k) {
            auto i=rows[k+5*m_probPage];
            auto& g=m_view==1?r.sections[i]:m_view==2?r.modes[i]:r.clicks[i];
            std::string title;
            if(m_view==1)title=fmt::format("{}-{}%",skill::bounds[i],skill::bounds[i+1]);
            else if(m_view==2)title=modes[i];
            else {
                auto n=m_personal[i];
                if(n>=state().results.size())title="Unmeasured";
                else {
                    auto const& e=state().results[n];
                    title=fmt::format("#{} {} {}",n+1,e.p1?"P1":"P2",e.down?"press":"up");
                }
            }
            auto detail=odds(g);
            if(m_view!=1 && g.enough()) {
                // Habit::sigma has a modeling floor. Show observed spread here.
                auto const& h=g.habit;
                double sd=std::sqrt(std::max(0.,(h.sq-h.sum*h.mean())/(h.n-1)));
                detail+=fmt::format("   {:+.2f}   SD {:.2f}",h.mean(),sd);
            }
            if(m_view==3 && !g.enough())detail+=fmt::format(" ({})",g.habit.n);
            float y=136.f-k*20.f;
            label(title,{131.f,y},.30f,{255,255,255},103.f,0.f);
            label(detail,{428.f,y},.30f,{218,238,225},186.f,1.f);
        }
        if(pages>1) {
            button(m_menu,"<",{181.f,30.f},28.f,[this]{if(m_probPage)--m_probPage;later();});
            label(fmt::format("{} / {}",m_probPage+1,pages),{CX,30.f},.32f);
            button(m_menu,">",{379.f,30.f},28.f,[this]{++m_probPage;later();});
        } else label("8+ observations per input required",{CX,29.f},.28f);
    }

    void showForecast() {
        auto& f=m_forecast;
        auto count=f.spots.size();
        auto pages=std::max<std::size_t>(1,(count+2)/3);
        m_probPage=std::min(m_probPage,pages-1);
        label(f.attempts<8?"Not enough data for risk estimates (8+ runs)":
            fmt::format("Deaths per {} normal runs   /   recent input",f.attempts),{CX,158.f},.30f);
        if(!count)label((f.legacy || !f.attempts)?"Older records lack usable death ticks":"No recorded impacts yet",{CX,110.f},.36f);
        for(std::size_t i=0;i<3 && m_probPage*3+i<count;++i) {
            auto& b=f.spots[m_probPage*3+i];auto& x=b.example;
            auto title=x.slot>=0?fmt::format("P{}  #{}  type {}",x.player,x.slot+1,x.type):
                fmt::format("Ticks {}-{}",240*(x.tick/240),240*(x.tick/240)+239);
            if(x.percent>=0)title+=fmt::format("  ~{:.1f}% GD",x.percent);
            auto rate=b.historical?fmt::format("{} old deaths",b.hits):
                f.attempts<8 || b.hits<3?fmt::format("{} deaths / low data",b.hits):
                fmt::format("{} / {}  ({:.0f}%)",b.hits,f.attempts,100.*b.hits/f.attempts);
            float y=136.f-i*32.f;
            label(title,{124.f,y},.30f,{255,229,172},196.f,0.f);
            label(rate,{435.f,y},.29f,{230,245,255},110.f,1.f);
            label(fmt::format("Timing {}   Missed {}   In window {}   Unknown {}",b.causes[0],b.causes[1],
                b.causes[2],b.causes[3]),{CX,y-13.f},.26f,{201,221,235},307.f);
        }
        label("In window? Check the transition. Timing is a clue only.",{CX,43.f},.25f);
        if(pages>1) {
            button(m_menu,"<",{181.f,23.f},25.f,[this]{if(m_probPage)--m_probPage;later();});
            label(fmt::format("{} / {}",m_probPage+1,pages),{CX,23.f},.28f);
            button(m_menu,">",{379.f,23.f},25.f,[this]{++m_probPage;later();});
        } else label(f.legacy?"Old ticks have no object. Missing ticks excluded.":"3+ deaths per obstacle for a rate",{CX,23.f},.26f);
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
        for (int c = 0; c < 5; ++c) label(head[c], {x[c], 232.f}, 0.33f, {255,225,125}, c==4 ? 97.f : 51.f);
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

    static bool stageReplay(std::filesystem::path const& path){
        auto& s=state();
        if(busy() || s.archive)return false;
        s.archive.emplace(State::Archive{});
        s.exchangeArchive();
        if(useAnalysis(path,false))return true;
        s.restoreArchive();
        return false;
    }
    static void playArchive(){
        togglePlayback();
        if(!busy())state().restoreArchive();
    }
    void analyses() {
        auto list = listAnalyses();
        if (list.empty()) return (void) label("Finished analyses show up here", {CX, 135.f}, 0.45f);
        constexpr size_t ROWS = 4;
        size_t pages = (list.size() + ROWS - 1) / ROWS;
        m_analysisPage = std::min(m_analysisPage, pages - 1);
        if(m_destination.empty())m_destination=Mod::get()->getSettingValue<std::string>("precision");
        label("Reanalyze in",{124,232},.31f,{255,219,130},78,0);
        int k=0;
        for(std::string dest:{"Fast","Normal","Max","Deep"}) {
            nativeButton(m_menu,dest,233.f+58*k++,232,52,21,[this,dest]{
                m_destination=dest;later();
            },dest==m_destination?"GJ_button_01.png":"GJ_button_04.png",.31f);
        }
        divider(214);
        label(inEditor()?"Open in play mode to rebuild Frame Gaps":"Reanalyze saves a new copy",
            {CX,54},.3f,{245,235,215});
        for (size_t row=0;row<ROWS && m_analysisPage*ROWS+row<list.size();++row) {
            auto path=list[m_analysisPage*ROWS+row];
            auto name=utf(path.stem());
            float y=193.f-row*37.f;
            auto cut=name.rfind(" - ");
            if(cut==std::string::npos) cut=name.rfind(' ');
            auto title=cut==std::string::npos?name:name.substr(0,cut);
            auto detail=cut==std::string::npos?std::string():name.substr(cut+(name.compare(cut,3," - ")==0?3:1));
            if(detail.size()==10 && detail.find_first_not_of("0123456789")==std::string::npos) {
                auto time=static_cast<std::time_t>(std::strtoll(detail.c_str(),nullptr,10));
                char stamp[32]{};
                if(auto t=std::localtime(&time)) {
                    std::strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M",t);
                    detail=stamp;
                }
            }
            label(title,{126.f,y+6.f},.33f,{255,255,255},118.f,0.f);
            label(detail,{126.f,y-7.f},.25f,{229,215,195},118.f,0.f);
            button(m_menu,"Load",{265.f,y},42.f,[this,path] {
                if(!useAnalysis(path)) return (void)Notification::create("Invalid analysis",NotificationIcon::Error)->show();
                m_inUse.clear();s_tab=3;
                later();
            },"GJ_button_02.png");
            if(!inEditor())button(m_menu,"Replay",{321.f,y},58.f,[this,path]{
                auto pl=PlayLayer::get();
                if(!pl || pl->m_isPracticeMode)
                    return (void)Notification::create("Leave practice mode first",NotificationIcon::Info)->show();
                if(!stageReplay(path))
                    return (void)Notification::create("Missing or invalid replay",NotificationIcon::Error)->show();
                m_inUse.clear();
                state().wantProjection=false;
                state().soloPlayback=false;
                run(playArchive);
            },"GJ_button_01.png");
            button(m_menu,"Reanalyze",{398.f,y},82.f,[this,path] {
                    if(auto pl=PlayLayer::get();pl && pl->m_isPracticeMode)
                        return (void)Notification::create("Leave practice mode first",NotificationIcon::Info)->show();
                    if(!useAnalysis(path)) return (void)Notification::create("Missing or invalid macro",NotificationIcon::Error)->show();
                    selectPrecision(m_destination);
                    state().requestLibrary=true;
                    run(toggleAnalysis);
                    state().requestLibrary=false;
                },"GJ_button_01.png");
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
        m_bandPage=tiers()>6?std::min<size_t>(1,m_bandPage):0;
        int start=int(m_bandPage)*6;
        divider(226);
        for (int i=start; i<std::min(tiers(),start+6); ++i) {
            float y=207.f-(i-start)*28.f;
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
                    if(i>=tiers())return;
                    auto& v = side ? bands()[i].hi : bands()[i].lo;
                    v = std::clamp((v >= 999 ? 13.0 : v) + d, 0.0, 999.0);
                    changed();
                };
                button(m_menu, "-", {x - 26.f, y}, 13.f, [move] { move(-0.5); });
                label(value >= 999 ? std::string("max") : fmt::format("{:g}", value), {x, y}, 0.32f, tierColor(i), 30.f);
                button(m_menu, "+", {x + 26.f, y}, 13.f, [move] { move(0.5); });
            }
            button(m_menu, bands()[i].on ? "On" : "Off", {385.f, y}, 30.f, [this, i] { if(i>=tiers())return; bands()[i].on = !bands()[i].on; changed(); },
                bands()[i].on ? "GJ_button_01.png" : "GJ_button_06.png");
            button(m_menu, "X", {430.f, y}, 16.f, [this, i] {
                if (tiers() > 1 && i<tiers()) bands().erase(bands().begin() + i);
                changed();
            }, "GJ_button_06.png");
        }
        divider(48);
        if(tiers()>6) {
            button(m_menu,"<",{139,29},22,[this]{m_bandPage=0;later();});
            label(m_bandPage?"2/2":"1/2",{175,29},.32f);
            button(m_menu,">",{210,29},22,[this]{m_bandPage=1;later();});
        }
        if(tiers()<12) button(m_menu,"Add band",{282,29},78,[this]{
            if(tiers()<12)bands().push_back({12,14,{255,255,255},true,""});
            m_bandPage=tiers()>6;changed();
        });
        button(m_menu,"Reset",{397,29},68,[this]{resetBands();changed();},"GJ_button_06.png");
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
            if(std::string_view(o.key)=="precision") selectPrecision(values[i]);
            else mod->setSettingValue<std::string>(o.key, values[i]);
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
            label("Choose a settings category", {CX, 235.f}, .39f, {255,225,125});
            for (size_t k = 0; k < pages; ++k) {
                float x = k % 2 == 0 ? 199.f : 361.f;
                float y = 205.f - 31.f * static_cast<float>(k / 2);
                button(m_menu, OPTIONS[sections[k]].section, {x,y}, 150.f, [this,k] {
                    m_optPage = k; m_optRow=0;
                    m_categories = false;
                    later();
                }, k < 4 ? "GJ_button_01.png" : "GJ_button_04.png");
            }
            label("Tap ! next to a setting for help", {CX, 24.f}, .3f, {245,235,215});
            return;
        }
        m_optPage = std::min(m_optPage, pages - 1);
        constexpr size_t rows=5;
        auto count=(sections[m_optPage+1]-sections[m_optPage]+rows-1)/rows;
        m_optRow=std::min(m_optRow,count-1);
        auto first=sections[m_optPage]+m_optRow*rows;
        auto heading=std::string(OPTIONS[sections[m_optPage]].section);
        if(count>1)heading+=fmt::format("   {}/{}",m_optRow+1,count);
        label(heading,{CX,235},.42f,{255,225,125});
        divider(219);
        for(size_t i=first;i<std::min(first+rows,sections[m_optPage+1]);++i) {
            Opt const& o=OPTIONS[i];
            float y=198.f-static_cast<float>(i-first)*32.f;
            label(o.label, {126.f, y}, 0.34f, {255,255,255}, 187.f, 0.f);
            button(m_menu, "!", {432.f, y}, 20.f, [&o] { FLAlertLayer::create(o.label, o.help, "OK")->show(); },
                "GJ_button_02.png");
            if (o.type == 'b') {
                bool on = Mod::get()->getSettingValue<bool>(o.key);
                button(m_menu, on ? "On" : "Off", {370.f, y}, 50.f, [this, &o] { change(o, 1); },
                    on ? "GJ_button_01.png" : "GJ_button_06.png");
            } else if (o.type == 's') {
                auto value=Mod::get()->getSettingValue<std::string>(o.key);
                if(std::string_view(o.key)=="precision" && value=="Deep" && customizedDeep(Mod::get()))
                    value="Deep (custom)";
                button(m_menu, value, {370.f, y}, 90.f, [this, &o] { change(o, 1); });
            } else if (o.type == 't') {
                button(m_menu, "Edit", {370.f, y}, 50.f, [] { openSettingsPopup(Mod::get()); }, "GJ_button_04.png");
            } else {
                auto value = o.type == 'i' ? std::to_string(Mod::get()->getSettingValue<int64_t>(o.key))
                                           : fmt::format("{:.4g}", Mod::get()->getSettingValue<double>(o.key));
                button(m_menu, "-", {335.f, y}, 20.f, [this, &o] { change(o, -1); });
                label(value, {370.f, y}, 0.35f, {255,235,164}, 44.f);
                button(m_menu, "+", {405.f, y}, 20.f, [this, &o] { change(o, 1); });
            }
        }
        divider(49);
        button(m_menu,"<",{193,29},30,[this,pages,sections] {
            if(m_optRow) --m_optRow;
            else {
                m_optPage=(m_optPage+pages-1)%pages;
                m_optRow=(sections[m_optPage+1]-sections[m_optPage]-1)/5;
            }
            later();
        });
        button(m_menu, "Categories", {CX, 28.f}, 86.f, [this] { m_categories = true; later(); }, "GJ_button_04.png");
        button(m_menu, ">", {367.f, 28.f}, 30.f, [this,pages,count] { if(++m_optRow==count){m_optRow=0;m_optPage=(m_optPage+1)%pages;} later(); });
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
    if(auto menu=MenuPopup::create(std::move(resume)))menu->show();
}

} // namespace afw
