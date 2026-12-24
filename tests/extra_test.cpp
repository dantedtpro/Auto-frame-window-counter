#include "../src/Report.hpp"
#include "../src/Gdr.hpp"
#include <cstdio>
using namespace afw;
int main() {
    std::vector<Click> c{{2, 4, 1, 2, true, false}, {52, 1, 0, 0, true, false}, {100, 8, 3, 4, false, true}};
    auto h = heatMap(c);
    auto html = report("<x>", 3.5, c);
    GdrReplay r; r.framerate = 240;
    r.inputs = {{10, 1, false, true}, {14, 1, false, false}, {20, 2, true, true}};
    auto data = r.exportData();
    if (data.isErr()) return 1;
    auto bytes = data.unwrap();
    auto back = GdrReplay::importData(bytes);
    if (back.isErr()) return 1;
    auto n = back.unwrap().inputs.size();
    std::printf("heat=%.2f/%.2f/%.2f html=%zu gdr=%zu\n", h[0], h[10], h[19], html.size(), n);
    return !(h[10] == 1 && h[0] == 0.25 && h[19] == 0.125 && n == 3 && html.find("&lt;x&gt;") != std::string::npos);
}
