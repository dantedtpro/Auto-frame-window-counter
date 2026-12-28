#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace afw::opt {
using std::size_t;
enum class Kind { Skip, Hold, Move };
struct Change {
    Kind kind;
    size_t press, pair;
    double delta;
};
struct Batch { size_t first, end; };

// Try groups first. Keep successful groups and split failing ones. The
// accepted set always corresponds to a single verified run from tick zero.
struct Search {
    std::vector<Change> edits, accepted;
    std::vector<Batch> pending;
    Batch current{};
    int attempts = 0;
    static constexpr int limit = 48;
    bool next() {
        if (pending.empty() || attempts >= limit) return false;
        ++attempts;
        current = pending.back();
        pending.pop_back();
        return true;
    }
    void report(bool ok) {
        auto [a,b] = current;
        if (ok) accepted.insert(accepted.end(), edits.begin()+a, edits.begin()+b);
        else if (b-a > 1) {
            size_t m = a+(b-a)/2;
            pending.push_back({m,b});
            pending.push_back({a,m});
        }
    }
};

template<class Inputs>
size_t neighbor(Inputs const& in, size_t i, int dir) {
    for (auto k = i; dir < 0 ? k > 0 : k+1 < in.size();) {
        if (dir < 0) --k; else ++k;
        if (in[k].button == in[i].button && in[k].p1 == in[i].p1) return k;
    }
    return in.size();
}

template<class Inputs, class Results>
Search plan(Inputs const& in, Results const& results) {
    Search s;
    std::vector<Change> moves;
    auto result = [&](auto const& press) {
        return std::find_if(results.begin(), results.end(), [&](auto const& r) {
            return r.down && r.valid() && !r.stale && r.p1 == press.p1 &&
                r.button == press.button && std::abs(r.time - press.time) < .00001;
        });
    };
    for (size_t i=0; i<in.size(); ++i) {
        if (!in[i].down) continue;
        auto r = result(in[i]);
        if (r == results.end()) continue;
        auto up = neighbor(in,i,1);
        if (up < in.size() && in[up].down) continue;
        auto prev = neighbor(in,i,-1);
        if (r->extra) {
            s.edits.push_back({Kind::Skip,i,up,0});
        } else if (r->joined && prev < in.size() && !in[prev].down) {
            s.edits.push_back({Kind::Hold,i,prev,0});
        } else if (up < in.size() && r->move != 0 && r->chainHi > 0) {
            auto next = neighbor(in,up,1);
            if (next == in.size() || !in[next].down) continue;
            auto target = result(in[next]);
            if (target == results.end() || target->extra || target->joined ||
                r->chainHi <= target->window || r->move < -r->early || r->move > r->late) continue;
            // Match the release policy used by the route analysis.
            double at = in[i].time + r->move;
            double end = in[up].time + ((!in[i].hold || at >= in[up].time) ? r->move : 0.);
            if (at < 1 || (prev < in.size() && at <= in[prev].time) ||
                end <= at || end >= in[next].time) continue;
            moves.push_back({Kind::Move,i,up,r->move});
        }
    }
    size_t count = s.edits.size();
    s.edits.insert(s.edits.end(), moves.begin(), moves.end());
    if (!moves.empty()) s.pending.push_back({count,s.edits.size()});
    if (count) s.pending.push_back({0,count});
    return s;
}

template<class Inputs>
bool render(Inputs const& original, Search const& s, Inputs& out) {
    out = original;
    std::vector<bool> used(out.size());
    auto apply = [&](Change c) {
        if (used[c.press] || (c.pair < out.size() && used[c.pair])) return false;
        used[c.press] = true;
        if (c.pair < out.size()) used[c.pair] = true;
        if (c.kind == Kind::Move) {
            auto& press = out[c.press];
            auto& release = out[c.pair];
            press.time += c.delta;
            if (!press.hold || press.time >= release.time) release.time += c.delta;
        } else {
            out[c.press].button = 0;
            if (c.pair < out.size()) out[c.pair].button = 0;
        }
        return true;
    };
    for (auto change : s.accepted) if (!apply(change)) return false;
    for (auto i = s.current.first; i < s.current.end; ++i) if (!apply(s.edits[i])) return false;
    std::erase_if(out, [](auto const& a) { return !a.button; });
    std::stable_sort(out.begin(),out.end(),[](auto const& a, auto const& b){return a.time<b.time;});
    bool held[2][4]{};
    for (auto const& input : out) {
        if (input.button < 1 || input.button > 3 || !std::isfinite(input.time) || input.time < 0) return false;
        auto& down = held[input.p1 ? 0 : 1][input.button];
        if (input.down == down) return false;
        down = input.down;
    }
    return !out.empty();
}
}
