#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

// Mapa de calor y reporte HTML (logica pura)
namespace afw {

struct Click { double percent, window, early, late; bool down, p2; };
constexpr int BINS = 20;

// calor de cada tramo de 5%: suma de 1/ventana (mas clicks y mas finos = mas calor), normalizado a 0..1
inline std::array<double, BINS> heatMap(std::vector<Click> const& clicks) {
    std::array<double, BINS> h{};
    for (auto const& c : clicks)
        h[std::clamp(static_cast<int>(c.percent / (100.0 / BINS)), 0, BINS - 1)] += 1.0 / std::max(c.window, 0.25);
    double top = *std::max_element(h.begin(), h.end());
    if (top > 0) for (auto& v : h) v /= top;
    return h;
}

inline std::string escapeHtml(std::string const& in) {
    std::string out;
    for (char c : in) {
        if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '&') out += "&amp;";
        else out += c;
    }
    return out;
}

inline std::string report(std::string const& level, double lstar, std::vector<Click> const& clicks) {
    auto num = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.4g", v); return std::string(b); };
    std::string html = "<!doctype html><meta charset=utf-8><title>Frame windows</title>"
        "<style>body{background:#12141f;color:#eee;font:15px sans-serif;max-width:760px;margin:24px auto;padding:0 12px}"
        "td,th{padding:3px 12px;text-align:right}</style>";
    html += "<h1>" + escapeHtml(level) + "</h1><p>(Precision is not Difficulty)</p><h2>L* " + num(lstar) + "</h2>";
    html += "<h3>Mapa de calor</h3><svg viewBox='0 0 400 100' width='100%'>";
    auto heat = heatMap(clicks);
    for (int i = 0; i < BINS; ++i) {
        double h = heat[i] * 90;
        html += "<rect x='" + num(i * 20) + "' y='" + num(95 - h) + "' width='18' height='" + num(h) +
            "' fill='hsl(" + num(120 * (1 - heat[i])) + ",80%,55%)'><title>" + num(i * 5) + "-" + num(i * 5 + 5) +
            "%</title></rect>";
    }
    html += "<rect y='96' width='400' height='1' fill='#777'/></svg>";
    html += "<h3>Clicks</h3><table><tr><th>#<th>%<th>Tipo<th>Ventana<th>Antes<th>Despues</tr>";
    int n = 0;
    for (auto const& c : clicks)
        html += "<tr><td>" + std::to_string(++n) + "<td>" + num(c.percent) + "<td>" + (c.down ? "press" : "release") +
            (c.p2 ? " P2" : "") + "<td>" + num(c.window) + "<td>" + num(c.early) + "<td>" + num(c.late) + "</tr>";
    return html + "</table><p>Solo practica y analisis.</p>";
}

} // namespace afw
