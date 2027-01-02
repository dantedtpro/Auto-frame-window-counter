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
    Search clipped(-6,6,2,Precision::Max);
    while(!clipped.done) clipped.report(clipped.offset==0 || clipped.offset==-1 || clipped.offset==-3);
    if(!clipped.capped || !clipped.split || clipped.count()!=3)return 1;
    Search d(-5, 5, 8, Precision::Normal); d.report(false);
    Search g(-5, 5, 20, Precision::Max);
    while (!g.done) g.report(g.offset == 0 || g.offset == 3);
    Search seeded(-8,8,30,Precision::Max);
    seeded.seed[1]=4;
    while(!seeded.done) seeded.report(seeded.offset==0 || seeded.offset==3 || seeded.offset==4);
    if(!seeded.split || seeded.count()!=3 || seeded.ok.contains(1)) return 1;
    int reuse = 0, plain = 0; // con bordes previos (buenos o malos) el resultado no cambia
    for (auto mode : {Precision::Normal, Precision::Max})
    for (int a = 0; a <= 12; ++a) for (int b = 0; b <= 12; ++b)
    for (int pa : {a, a > 2 ? a - 2 : 0, a + 3}) {
        Search s(-30, 30, 64, mode);
        s.seed[0] = pa; s.seed[1] = b;
        int steps = 0;
        while (!s.done && steps++ < 1000) s.report(s.offset >= -a && s.offset <= b);
        if (!s.done || s.count() != a + b + 1) ++fails;
        if (pa == a) reuse += steps;
        Search u(-30, 30, 64, mode);
        while (pa == a && !u.done) { u.report(u.offset >= -a && u.offset <= b); ++plain; }
    }
    std::printf("pruebas %d contra %d\n", reuse, plain);
    std::printf("casos=%d fallos=%d desync=%d partida=%d\n", cases, fails, d.desync, g.split && g.count() == 2);
    return fails || !d.desync || !g.split;
}
