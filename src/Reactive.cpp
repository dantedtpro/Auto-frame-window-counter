#include "Session.hpp"
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/EditorUI.hpp>

using namespace geode::prelude;

namespace afw {

std::vector<Obj> snapshot(GJBaseGameLayer* layer) {
    std::vector<Obj> out;
    for (auto o : CCArrayExt<GameObject*>(layer->m_objects)) {
        if(o->m_objectType==GameObjectType::Decoration) continue;
        uint64_t key = 1469598103934665603ull;
        for (float v : {static_cast<float>(o->m_objectID), o->getPositionX(), o->getPositionY(), o->getRotation(),
                        o->getScaleX(), o->getScaleY(), static_cast<float>(o->isFlipX() + 2 * o->isFlipY())})
            key = (key ^ static_cast<uint64_t>(static_cast<int64_t>(std::round(v * 20.f)))) * 1099511628211ull;
        out.push_back({key, o->getPositionX(), o->m_objectID,o->getPositionY(),
                       15.f*std::max(std::abs(o->getScaleX()),std::abs(o->getScaleY()))});
    }
    std::sort(out.begin(), out.end());
    return out;
}

uint64_t levelHash(std::vector<Obj> const& list) {
    uint64_t h = 1469598103934665603ull;
    for (auto const& o : list) h = (h ^ o.hash) * 1099511628211ull;
    return h;
}

// Compare both positions of a moved object. A drag within one route
// segment resolves to one input even when several blocks were selected.
static std::set<size_t> markEdits(std::vector<Obj> const& now) {
    auto& s=state();
    if(s.results.empty()) return {};
    std::vector<Obj> changes;
    std::set_symmetric_difference(s.objects.begin(),s.objects.end(),now.begin(),now.end(),
                                  std::back_inserter(changes));
    std::set<size_t> changed;
    for(auto const& o:changes) {
        auto i=affected(o,s.results,s.proj);
        if(i==s.results.size()) continue;
        s.results[i].stale=true;
        changed.insert(i);
    }
    if(!changed.empty()) s.markersDirty=true;
    return changed;
}

// cada 0.5 s: actua cuando el nivel cambio y ya se quedo quieto (soltaste el objeto)
void watchLevel() {
    auto editor = LevelEditorLayer::get();
    auto& s = state();
    if (!editor || busy()) return;
    refreshVisuals(editor); // los numeros se ven sin estar probando
    if (!s.showInEditor || (editor->m_editorUI && editor->m_editorUI->m_isPaused)) return;
    if (editor->m_playbackMode != PlaybackMode::Not) return;
    auto now=snapshot(editor);
    auto hash=levelHash(now);
    if(s.fresh || !s.tracking) {
        bool analyze=s.fresh && s.results.empty() && Mod::get()->getSettingValue<bool>("editor-auto");
        s.fresh=false;
        s.tracking=true;
        s.objects=std::move(now);
        s.seen=hash;
        if(analyze) toggleAnalysis();
        return;
    }
    if(hash!=s.seen) {s.seen=hash; return;}
    if(hash==levelHash(s.objects)) return;
    auto changed=markEdits(now);
    s.objects=std::move(now);
    if(!changed.empty()) {
        s.mapsOutdated=true;
        projClear();
        saveResults(editor->m_level);
    }
    if(!changed.empty() && Mod::get()->getSettingValue<std::string>("reactive")!="Mark")
        reanalyzeLocal(changed);
}

} // namespace afw
