#include "../src/Analyzer.hpp"
#include <cstdio>
#include <cstdlib>
using namespace afw;
int main() {
    int fails = 0, cases = 0;
    for (auto mode : {Precision::Fast, Precision::Normal, Precision::Max})
    for (int a = 0; a <= 20; ++a) for (int b = 0; b <= 20; ++b)
    for (int lim : {3, 100}) for (int cap : {8, 64}) {
        Search s(-lim, lim, cap, mode);
        int guard = 0;
        while (!s.done && guard++ < 1000) s.report(s.offset >= -a && s.offset <= b);
        int real = std::min(a, lim) + std::min(b, lim) + 1;
        ++cases;
        bool good = s.done && !s.desync && (real > cap ? s.capped : (!s.capped && s.count() == real && !s.split));
        if (!good) ++fails;
    }
    Search d(-5, 5, 8, Precision::Normal); d.report(false);
    Search g(-5, 5, 20, Precision::Max);
    while (!g.done) g.report(g.offset == 0 || g.offset == 3);
    std::printf("casos=%d fallos=%d desync=%d partida=%d\n", cases, fails, d.desync, g.split && g.count() == 2);
    return fails || !d.desync || !g.split;
}
