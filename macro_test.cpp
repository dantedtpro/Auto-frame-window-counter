#include "../src/MacroParse.hpp"
#include <cstdio>
using namespace afw::macro;
int main() {
    auto bytes = [](std::string const& s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    nlohmann::json g = {{"framerate", 60}, {"inputs", {{{"frame", 5}, {"btn", 1}, {"2p", false}, {"down", true}}}}};
    auto a = parse(nlohmann::json::to_msgpack(g), "a.gdr");
    auto b = parse(bytes(g.dump()), "a.gdr.json");
    auto c = parse(bytes(R"({"meta":{"fps":240},"events":[{"frame":3,"down":true,"p2":true}]})"), "a.mhr.json");
    auto d = parse(bytes("fps: 240\nframes\n3 7\n0 9\n"), "a.xbot");
    std::vector<uint8_t> z(14, 0);
    float delta = 1 / 240.f, one = 1; std::memcpy(&z[0], &delta, 4); std::memcpy(&z[4], &one, 4);
    z[8] = 9; z[12] = '1'; z[13] = '1';
    auto e = parse(z, "a.zbf");
    auto bad = parse(bytes("{}"), "x.json");
    std::printf("%zu %g %zu %zu %zu %g\n", a.actions.size(), b.fps, c.actions.size(), d.actions.size(), e.actions.size(), e.fps);
    return !(a.fps == 60 && a.actions[0].frame == 5 && b.actions.size() == 1 && c.actions[0].p2 && d.actions.size() == 2 &&
        d.actions[0].down && d.actions[0].p2 && e.actions[0].frame == 9 && e.actions[0].down && !e.actions[0].p2 && !bad.error.empty());
}
