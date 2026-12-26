#include "Session.hpp"
#include <functional>

using namespace geode::prelude;

namespace afw {

std::vector<Obj> snapshot(GJBaseGameLayer* layer) {
    std::vector<Obj> out;
    for (auto o : CCArrayExt<GameObject*>(layer->m_objects)) {
        uint64_t key = 1469598103934665603ull;
        for (float v : {static_cast<float>(o->m_objectID), o->getPositionX(), o->getPositionY(), o->getRotation(),
                        o->getScaleX(), o->getScaleY(), static_cast<float>(o->isFlipX() + 2 * o->isFlipY())})
            key = (key ^ static_cast<uint64_t>(static_cast<int64_t>(v * 100.f))) * 1099511628211ull;
        out.push_back({key, o->getPositionX(), o->m_objectID});
    }
    std::sort(out.begin(), out.end());
    return out;
}

uint64_t levelHash(std::vector<Obj> const& list) {
    uint64_t h = 1469598103934665603ull;
    for (auto const& o : list) h = (h ^ o.hash) * 1099511628211ull;
    return h;
}

// marca como viejos los clicks desde el cambio en adelante
static void markStale(Change const& c) {
    auto& s = state();
    if (s.results.empty()) return;
    // solo el click que pasa por el objeto: el ultimo antes de el
    size_t pick = 0;
    for (size_t i = 0; i < s.results.size(); ++i)
        if (s.results[i].x <= c.x + 30.f) pick = i;
    s.results[pick].stale = true;
    int n = 1;
    if (pick + 1 < s.results.size() && s.results[pick + 1].x <= c.x + 90.f) { // el click que viene justo despues
        s.results[pick + 1].stale = true;
        ++n;
    }
    if (!n) return;
    s.changedId = c.id;
    s.markersDirty = true;
    Notification::create(fmt::format("Object {} changed: measuring {} click again", c.id, n),
        NotificationIcon::Warning)->show();
}

// cada 0.5 s: actua cuando el nivel cambio y ya se quedo quieto (soltaste el objeto)
void watchLevel() {
    auto editor = LevelEditorLayer::get();
    auto& s = state();
    if (!editor || busy()) return;
    refreshVisuals(editor); // los numeros se ven sin estar probando
    if (!s.showInEditor) return;
    if (editor->m_playbackMode != PlaybackMode::Not) return;
    if (s.fresh) {
        s.fresh = false;
        s.objects = snapshot(editor);
        s.seen = levelHash(s.objects);
        if (Mod::get()->getSettingValue<bool>("editor-auto")) return toggleAnalysis();
    }
    auto now = snapshot(editor);
    if (s.objects.empty()) {
        s.objects = now;
        s.seen = levelHash(now);
        if (s.savedHash && s.savedHash != s.seen) for (auto& r : s.results) r.stale = true;
        return;
    }
    auto hash = levelHash(now);
    bool still = hash == s.seen;
    s.seen = hash;
    if (!still) return;
    auto c = diff(s.objects, now);
    if (!c.any) return;
    s.objects = std::move(now);
    markStale(c);
    if (Mod::get()->getSettingValue<std::string>("reactive") != "Mark") reanalyze();
}

} // namespace afw
