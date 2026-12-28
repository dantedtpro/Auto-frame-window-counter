#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <unordered_map>
#include <vector>

namespace afw::gaps {
struct Box { float x, y, w, h; };
// Draw only the parts of a past hitbox outside the current player(s).
template<class Emit>
void outside(Box b, Box const* players, int count, Emit const& emit) {
    if (count == 0) { emit(b); return; }
    auto p = *players;
    float l = std::max(b.x,p.x), r = std::min(b.x+b.w,p.x+p.w);
    float d = std::max(b.y,p.y), u = std::min(b.y+b.h,p.y+p.h);
    if (r <= l || u <= d) return outside(b,players+1,count-1,emit);
    if (l > b.x) outside({b.x,b.y,l-b.x,b.h},players+1,count-1,emit);
    if (r < b.x+b.w) outside({r,b.y,b.x+b.w-r,b.h},players+1,count-1,emit);
    if (d > b.y) outside({l,b.y,r-l,d-b.y},players+1,count-1,emit);
    if (u < b.y+b.h) outside({l,u,r-l,b.y+b.h-u},players+1,count-1,emit);
}

struct Range { float low, high; };
struct Span { int x; float low, high; int safe; };

// Keep disjoint routes separate. Each column samples the middle of one world unit.
struct Column {
    std::vector<Range> safe, failed;
    static void merge(std::vector<Range>& ranges, Range add) {
        auto i = ranges.begin();
        while (i != ranges.end() && i->high < add.low) ++i;
        if (i == ranges.end() || i->low > add.high) {
            ranges.insert(i, add);
            return;
        }
        i->low = std::min(i->low, add.low);
        i->high = std::max(i->high, add.high);
        while (i + 1 != ranges.end() && (i + 1)->low <= i->high) {
            i->high = std::max(i->high, (i + 1)->high);
            ranges.erase(i + 1);
        }
    }
    void emit(int x, std::vector<Span>& out) const {
        for (auto r : safe) out.push_back({x, r.low, r.high, 1});
        for (auto r : failed) {
            for (auto s : safe) {
                if (s.high <= r.low) continue;
                if (s.low >= r.high) break;
                if (s.low > r.low) out.push_back({x, r.low, s.low, 0});
                r.low = std::max(r.low, s.high);
                if (r.low >= r.high) break;
            }
            if (r.low < r.high) out.push_back({x, r.low, r.high, 0});
        }
    }
};
// Convert samples at column centres into shared endpoints. Only join bands
// with an unambiguous neighbour. A portal or a fork keeps its vertical edge.
template<class Draw>
void contours(std::vector<Span>& spans, Draw draw) {
    std::sort(spans.begin(), spans.end(), [](Span a, Span b) {
        if (a.x != b.x) return a.x < b.x;
        return a.low < b.low;
    });
    for (std::size_t i = 0; i < spans.size(); ++i) {
        auto const& a = spans[i];
        auto side = [&](int direction) {
            Range edge{a.low, a.high};
            auto j = static_cast<std::ptrdiff_t>(i) + direction;
            for (; j >= 0 && static_cast<std::size_t>(j) < spans.size(); j += direction) {
                auto const& b = spans[j];
                if (b.x == a.x) continue;
                if (b.x != a.x + direction) break;
                if (a.safe != b.safe || a.high <= b.low || b.high <= a.low) continue;
                // Smooth each boundary independently at splits and merges.
                if (std::abs(a.low - b.low) <= 3.f) edge.low = (a.low + b.low) * .5f;
                if (std::abs(a.high - b.high) <= 3.f) edge.high = (a.high + b.high) * .5f;
            }
            return edge;
        };
        draw(a, side(-1), side(1));
    }
}

struct Map {
    std::unordered_map<int, Column> columns;
    void add(Box b, bool survived) {
        if (!(std::abs(b.x) < 1e7f && std::abs(b.y) < 1e7f &&
              b.w > 0 && b.w < 1000 && b.h > 0 && b.h < 1000)) return;
        for (int x = static_cast<int>(std::ceil(b.x - .5f)); x + .5f < b.x + b.w; ++x) {
            auto& c = columns[x];
            Column::merge(survived ? c.safe : c.failed, {b.y, b.y + b.h});
        }
    }
    std::vector<Span> finish() {
        std::vector<Span> out;
        for (auto const& [x, column] : columns) column.emit(x, out);
        columns.clear();
        return out;
    }
};
}
