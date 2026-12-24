#include "Session.hpp"
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/utils/cocos.hpp>
#include <algorithm>

using namespace geode::prelude;

namespace afw {
namespace {

class MenuPopup : public Popup {
    geode::Function<void()> m_resume;
    CCNode* m_page = nullptr;
    CCMenu* m_pageMenu = nullptr;
    int m_tab = 0;
    bool m_byDifficulty = false;

    bool init(geode::Function<void()> resume) {
        if (!Popup::init(380.f, 270.f, "GJ_square02.png")) return false;
        m_resume = std::move(resume);
        this->setTitle("Auto Frame Window");
        if (auto logo = CCSprite::create("afw-button.png"_spr)) {
            logo->setScale(30.f / logo->getContentWidth());
            logo->setPosition({352.f, 248.f});
            m_mainLayer->addChild(logo);
        }
        auto tabs = CCMenu::create();
        tabs->setPosition({0.f, 0.f});
        m_mainLayer->addChild(tabs);
        char const* names[] = {"Inicio", "Clicks", "Mapa", "Entrenar", "Opciones"};
        for (int i = 0; i < 5; ++i)
            button(tabs, names[i], {48.f + i * 71.f, 222.f}, [this, i] { m_tab = i; later(); });
        rebuild();
        return true;
    }

    template <class F>
    void button(CCMenu* menu, std::string const& text, CCPoint pos, F callback) {
        auto sprite = ButtonSprite::create(text.c_str());
        sprite->setScale(0.55f);
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [callback](auto) { callback(); });
        item->setPosition(pos);
        menu->addChild(item);
    }

    void label(std::string const& text, CCPoint pos, float scale, ccColor3B color = {255, 255, 255}) {
        auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        l->limitLabelWidth(340.f, scale, 0.1f);
        l->setPosition(pos);
        l->setColor(color);
        m_page->addChild(l);
    }

    void run(void (*action)()) {
        auto resume = std::move(m_resume);
        this->onClose(nullptr);
        if (resume) resume();
        action();
    }

    void later() {
        Loader::get()->queueInMainThread([self = Ref(this)] { self->rebuild(); });
    }

    void rebuild() {
        if (m_page) m_page->removeFromParent();
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page);
        m_pageMenu = CCMenu::create();
        m_pageMenu->setPosition({0.f, 0.f});
        m_page->addChild(m_pageMenu, 2);
        switch (m_tab) {
            case 0: home(); break;
            case 1: clicks(); break;
            case 2: map(); break;
            case 3: train(); break;
            default: options();
        }
    }

    void home() {
        auto const& results = state().results;
        double hardest = 0;
        int counts[TIERS] = {}, valid = 0;
        for (auto const& r : results) {
            if (!r.valid()) continue;
            ++valid;
            ++counts[tierOf(r.window)];
            if (hardest == 0 || r.window < hardest) hardest = r.window;
        }
        label(state().lstar > 0 ? fmt::format("L* {:.3f}", state().lstar) : "Sin analisis", {190.f, 188.f}, 0.8f);
        label(fmt::format("{} medidos, mas dificil: {:.3g} f", valid, hardest), {190.f, 160.f}, 0.4f);
        for (int i = 0; i < TIERS; ++i) {
            float x = 30.f + i * 40.f;
            auto chip = CCLayerColor::create({0, 0, 0, 90}, 36.f, 42.f);
            chip->setPosition({x - 18.f, 96.f});
            m_page->addChild(chip, -1);
            label(tierShort(TIERS - 1 - i), {x, 128.f}, 0.3f, tierColor(TIERS - 1 - i));
            label(std::to_string(counts[TIERS - 1 - i]), {x, 108.f}, 0.45f, tierColor(TIERS - 1 - i));
        }
        button(m_pageMenu, "Analizar", {80.f, 55.f}, [this] { run(toggleAnalysis); });
        button(m_pageMenu, "Replay", {190.f, 55.f}, [this] { run(togglePlayback); });
        button(m_pageMenu, "Ajustes", {300.f, 55.f}, [] { openSettingsPopup(Mod::get()); });
        button(m_pageMenu, "Importar macro", {100.f, 27.f}, [this] { importMacro(); later(); });
        button(m_pageMenu, "Reporte", {220.f, 27.f}, [] { exportReport(); });
        button(m_pageMenu, "Mis intentos", {315.f, 27.f}, [this] { forgetImport(); later(); });
        button(m_pageMenu, "Recalcular", {130.f, 8.f}, [this] { run(reanalyze); });
        button(m_pageMenu, "Deshacer", {250.f, 8.f}, [] { restoreMacro(); });
        button(m_pageMenu, "Grabar video", {190.f, 80.f}, [this] { run(recordVideo); });
        label("Solo practica y analisis", {190.f, 250.f}, 0.28f, {170, 170, 170});
    }

    void clicks() {
        auto list = state().results;
        std::erase_if(list, [](Result const& r) { return !r.valid(); });
        if (m_byDifficulty) std::stable_sort(list.begin(), list.end(),
            [](Result const& a, Result const& b) { return a.window < b.window; });
        button(m_pageMenu, m_byDifficulty ? "Orden: dificultad" : "Orden: nivel", {190.f, 192.f},
            [this] { m_byDifficulty = !m_byDifficulty; later(); });

        auto scroll = ScrollLayer::create(CCSize{340.f, 160.f});
        scroll->setPosition({20.f, 15.f});
        m_page->addChild(scroll);
        size_t shown = std::min<size_t>(list.size(), 200); // limite para no trabar
        float height = std::max(160.f, shown * 18.f);
        scroll->m_contentLayer->setContentSize({340.f, height});
        for (size_t i = 0; i < shown; ++i) {
            auto const& r = list[i];
            auto text = fmt::format("{:.1f}%  {}{}  {:.3g}{} f   -{:.3g} / +{:.3g}",
                state().end > 0 ? r.time * 100.0 / state().end : 0.0,
                r.down ? "press" : "release", r.p1 ? "" : " P2", r.window, r.tag, r.early, r.late);
            if (r.extra) text += "  [DE MAS]";
            if (r.stale) text = "~ " + text;
            if (r.shift != 0) text += fmt::format("  movido {:+.3g}f", r.shift);
            if (r.delta != 0) text += fmt::format("  ancho {:+.3g}", r.delta);
            if (r.chainLo >= 0) text += fmt::format("  sig {:.3g}-{:.3g}f", r.chainLo, r.chainHi);
            if (r.window < 4) text += fmt::format("  60:{:.0f}% 144:{:.0f}%",
                fpsChance(r.window, 60) * 100, fpsChance(r.window, 144) * 100);
            if (r.gain > 0) text += fmt::format("  ruta {:+.3g}f (+{:.3g})", r.move, r.gain);
            auto l = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            l->limitLabelWidth(326.f, 0.35f, 0.1f);
            l->setColor(tierColor(tierOf(r.window)));
            l->setAnchorPoint({0.f, 0.5f});
            l->setPosition({8.f, height - 9.f - i * 18.f});
            scroll->m_contentLayer->addChild(l);
        }
        scroll->scrollToTop();
    }

    void map() {
        auto list = clickList();
        if (list.empty()) return label("Primero analiza el nivel", {190.f, 120.f}, 0.45f);
        auto heat = heatMap(list);
        auto draw = CCDrawNode::create();
        m_page->addChild(draw);
        int worst = 0;
        for (int i = 0; i < BINS; ++i) {
            if (heat[i] > heat[worst]) worst = i;
            float v = static_cast<float>(heat[i]), x = 30.f + i * 16.f;
            ccColor4F color{std::min(1.f, 2 * v), std::min(1.f, 2 - 2 * v), 0.2f, 1.f};
            CCPoint p[4] = {{x, 50.f}, {x + 14, 50.f}, {x + 14, 52 + v * 110}, {x, 52 + v * 110}};
            draw->drawPolygon(p, 4, color, 0.f, color);
        }
        label(fmt::format("Zona mas dificil: {}% - {}%", worst * 5, worst * 5 + 5), {190.f, 188.f}, 0.45f);
        label("0%", {37.f, 35.f}, 0.3f);
        label("50%", {190.f, 35.f}, 0.3f);
        label("100%", {343.f, 35.f}, 0.3f);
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
            label("Juga varios intentos despues de analizar", {190.f, 140.f}, 0.4f);
            label("(minimo 5 veces por click)", {190.f, 118.f}, 0.35f);
            return;
        }
        double bias = sum / samples;
        label(fmt::format("Tu sesgo: {:.2f} f {}", std::abs(bias), bias > 0 ? "tarde" : "antes"), {190.f, 192.f}, 0.5f);
        label(fmt::format("~{:.0f} intentos para pasar {} clicks con datos", std::min(1.0 / all, 1e12), rows.size()),
            {190.f, 170.f}, 0.35f);
        label("Practica estos primero:", {190.f, 145.f}, 0.4f);
        std::sort(rows.begin(), rows.end(), [](Row const& a, Row const& b) { return a.chance < b.chance; });
        for (size_t i = 0; i < std::min<size_t>(rows.size(), 5); ++i) {
            auto const& r = *rows[i].r;
            double move = aim(r.early, r.late);
            auto tip = std::abs(move) < 0.5 ? std::string("ref. centrada")
                : fmt::format("ref. +{:.1f}f {}", std::abs(move), move > 0 ? "despues" : "antes");
            label(fmt::format("#{} ({:.0f}%): {:.0f}% de acierto, {}", rows[i].n,
                state().end > 0 ? r.time * 100 / state().end : 0.0, rows[i].chance * 100, tip),
                {190.f, 120.f - i * 20.f}, 0.33f, tierColor(tierOf(r.window)));
        }
    }

    void cycle(char const* key, char const* title, std::vector<std::string> values, float y) {
        auto now = Mod::get()->getSettingValue<std::string>(key);
        button(m_pageMenu, fmt::format("{}: {}", title, now), {105.f, y}, [this, key, values, now] {
            auto it = std::find(values.begin(), values.end(), now);
            size_t i = it == values.end() ? 0 : (it - values.begin() + 1) % values.size();
            Mod::get()->setSettingValue<std::string>(key, values[i]);
            later();
        });
    }

    void toggle(char const* key, char const* title, CCPoint pos) {
        bool on = Mod::get()->getSettingValue<bool>(key);
        button(m_pageMenu, fmt::format("{}: {}", title, on ? "si" : "no"), pos, [this, key, on] {
            Mod::get()->setSettingValue<bool>(key, !on);
            state().markersDirty = true;
            later();
        });
    }

    void options() {
        cycle("precision", "Precision", {"Rapida", "Normal", "Maxima"}, 180.f);
        cycle("subframe", "CBF", {"No", "1/2", "1/4", "1/8", "1/16"}, 145.f);
        cycle("precision-shows", "Abajo", {"Nivel", "Acumulada"}, 110.f);
        toggle("releases", "Releases", {105.f, 75.f});
        toggle("skip-tap-releases", "Saltar tap", {105.f, 40.f});
        toggle("markers", "Aros", {285.f, 180.f});
        toggle("tiers", "Rangos", {285.f, 145.f});
        toggle("feedback", "Timing", {285.f, 110.f});
        toggle("intro", "Intro", {285.f, 75.f});
        toggle("hide-level", "Turbo", {285.f, 40.f});
        toggle("timing-bar", "Barra", {105.f, 12.f});
        toggle("heatbar", "Franja calor", {285.f, 12.f});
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
