#include "../src/Precision.hpp"
#include <cstdio>
using namespace afw;
int main() {
    std::vector<Timing> one{{10, 1}}, wide{{10, 4}}, two{{10, 1}, {20, 1}};
    double a = precision(one), b = precision(wide), c = precision(two);
    double err = std::abs(expectedTime(one, a, {}) - 86400);
    std::printf("L1=%.3f L4=%.3f L2=%.3f err=%g\n", a, b, c, err);
    Model linked; linked.linked = true;
    std::vector<Timing> far{{10, 1}, {60, 1}}, spam{{10, 1}, {10.03, 1}, {10.06, 1}, {10.09, 1}};
    double f1 = precision(far), f2 = precision(far, linked), s1 = precision(spam), s2 = precision(spam, linked);
    std::printf("lejos %.3f/%.3f spam %.3f/%.3f\n", f1, f2, s1, s2);
    if (std::abs(f1 - f2) / f1 > 0.02 || s2 >= s1 * 0.8) return 1;
    return !(a > b && c > a && std::abs(a / b - 4) < 1e-3 && err < 1e-3);
}
