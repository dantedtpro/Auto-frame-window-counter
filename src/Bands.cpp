#include "Session.hpp"
#include <cstdlib>
#include <sstream>

using namespace geode::prelude;

namespace afw {

// como el contador de los videos de Nan GD
static std::vector<Band> defaults() {
    return {{0, 1, {255,95,135}, true, ""}, {1, 2, {255,95,80}, true, ""}, {2, 3, {255,180,85}, true, ""},
        {3, 4, {255,245,140}, true, ""}, {4, 5, {130,235,140}, true, ""}, {5, 6, {130,245,250}, true, ""},
        {6, 8, {115,185,250}, true, ""}, {8, 10, {120,125,250}, true, "<10"}, {10, 12.01, {185,130,250}, true, "<=12"}};
}

// "lo,hi,r,g,b,on;..." en los valores guardados del mod
std::vector<Band>& bands() {
    static std::vector<Band> list;
    static bool loaded = false;
    if (loaded) return list;
    loaded = true;
    std::stringstream all(Mod::get()->getSavedValue<std::string>("bands-v2"));
    for (std::string item; std::getline(all, item, ';');) {
        std::stringstream in(item);
        double v[6];
        int n = 0;
        for (std::string part; n < 6 && std::getline(in, part, ',');) v[n++] = std::atof(part.c_str());
        std::string name;
        std::getline(in, name);
        if (n == 6) list.push_back({v[0], v[1], {static_cast<GLubyte>(v[2]), static_cast<GLubyte>(v[3]),
            static_cast<GLubyte>(v[4])}, v[5] != 0, name});
    }
    if (list.empty()) list = defaults();
    return list;
}

void saveBands() {
    std::string out;
    for (auto const& b : bands())
        out += fmt::format("{},{},{},{},{},{},{};", b.lo, b.hi, int(b.color.r), int(b.color.g), int(b.color.b), int(b.on), b.name);
    Mod::get()->setSavedValue("bands-v2", out);
}

void resetBands() { bands() = defaults(); saveBands(); }

int tiers() { return static_cast<int>(bands().size()); }

static double top() {
    double value = 0;
    for (auto const& band : bands()) value = std::max(value, band.hi);
    return value;
}

int tierOf(double window) {
    auto const& list = bands();
    double const last = top(); // la banda mas alta incluye su limite (12-14 muestra el 14)
    for (size_t i = 0; i < list.size(); ++i)
        if (window >= list[i].lo && (window < list[i].hi || (list[i].hi == last && window <= last + 0.001)))
            return static_cast<int>(i);
    return -1;
}

// hasta donde se mide: el final de la ultima banda, o "max window" si es abierta (10+)
int measureLimit() {
    if((state().profile.empty()?Mod::get()->getSettingValue<std::string>("precision"):state().profile)=="Deep")
        return static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-window"));
    double const last = top();
    return last < 999 ? std::max(1, static_cast<int>(last + 0.001))
                      : static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-window"));
}

std::string tierShort(int tier) {
    auto const& b = bands()[tier];
    if (!b.name.empty()) return b.name;
    return b.hi >= 999 ? fmt::format("{:g}+", b.lo) : fmt::format("{:g}-{:g}", b.lo, b.hi);
}

ccColor3B tierColor(int tier) {
    return tier < 0 || tier >= tiers() ? ccColor3B{255, 255, 255} : bands()[tier].color;
}

// fuera de la ultima banda (o cortado por "max window") no aparece
bool shownResult(Result const& r) {
    return r.valid() && r.tag != "+" && tierOf(r.window) >= 0; // "+" = paso el limite
}

std::string soundFile(double window) {
    int f = static_cast<int>(window);
    f = f >= 5 ? 5 : f <= 1 ? 0 : f;
    auto dir = std::filesystem::path(Mod::get()->getResourcesDir().native());
    return utf(dir / fmt::format("{}f_SFX.mp3", f));
}

} // namespace afw
