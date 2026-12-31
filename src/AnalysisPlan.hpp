#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <utility>

namespace afw::plan {
// Map trials are interleaved with ordinary inputs, sometimes dozens at
// once. Never multiply their combined cost by the remaining input count.
struct AnalysisTime {
    struct Rate {
        double seconds=0;
        std::size_t samples=0;
        void add(double t) {if(t>=0 && std::isfinite(t)){seconds+=t;++samples;}}
        double cost(std::size_t n) const {return n && samples ? seconds*n/samples : 0.;}
    } press,release,map;
    std::size_t edgeTrials=0;
    int remaining(std::size_t presses,std::size_t releases,std::size_t probes) const {
        auto n=press.samples+release.samples;
        auto elapsed=press.seconds+release.seconds+map.seconds;
        if(elapsed<1.5 || (presses+releases ? n<4 : map.samples<3)) return -1;
        // An unobserved release may be minutes away. Use the pooled input
        // rate for unseen input classes and a one-trial prior for open paths.
        double mean=n?(press.seconds+release.seconds)/n:0.;
        double left=(press.samples?press.cost(presses):mean*presses)
                  +(release.samples?release.cost(releases):mean*releases)
                  +(map.samples?map.cost(probes):(press.seconds+release.seconds)*probes/std::max(n,edgeTrials?edgeTrials:std::size_t{1}));

        if(!std::isfinite(left) || left>1.e9) return -1;
        return static_cast<int>(std::ceil(left));
    }
};

// A shared button has one result and up to two world positions. Separate
// two-player controls remain distinct even on exactly simultaneous ticks.
template<class Result,class Draw>
void markerPositions(Result const& r,Draw draw) {
    if(r.x || r.y || r.sharedDual) draw(r.x,r.y);
    if(r.sharedDual && (r.x2!=r.x || r.y2!=r.y)) draw(r.x2,r.y2);
}

template<class Results> void normalizeWindows(Results& windows,bool independent) {
    std::stable_sort(windows.begin(),windows.end(),[](auto const& a,auto const& b){return a.time<b.time;});
    std::size_t used=0;
    for(auto& r:windows) {
        if(independent) r.sharedDual=false;
        bool duplicate=false;
        for(auto j=used;j>0 && windows[j-1].time==r.time;--j) {
            auto& a=windows[j-1];
            if(a.button!=r.button || a.down!=r.down) continue;
            bool mirror=!independent && ((a.sharedDual && a.x2==r.x && a.y2==r.y) ||
                (r.sharedDual && r.x2==a.x && r.y2==a.y));
            if(a.p1!=r.p1 && !mirror) continue;
            // Do not replace a measured window with a desynced mirror.
            if(a.valid() && !r.valid() && r.sharedDual && !a.sharedDual) {
                a.sharedDual=true;
                a.x2=a.p1==r.p1?r.x2:r.x;
                a.y2=a.p1==r.p1?r.y2:r.y;
            } else if((r.sharedDual && !a.sharedDual) || (r.valid() && !a.valid())) {
                if(a.sharedDual && !r.sharedDual) {
                    r.sharedDual=true;
                    r.x2=a.p1==r.p1?a.x2:a.x;
                    r.y2=a.p1==r.p1?a.y2:a.y;
                }
                a=std::move(r);
            }
            duplicate=true;
            break;
        }
        if(!duplicate) {
            if(&windows[used]!=&r) windows[used]=std::move(r);
            ++used;
        }
    }
    windows.resize(used);
}

// New set for each click. Rounding to the CBF grid can collapse several samples.
inline void candidates(std::vector<int>& out, int early, int late, bool refine) {
    if (!refine) out.clear();
    auto add = [&](int offset) {
        if (std::find(out.begin(), out.end(), offset) == out.end()) out.push_back(offset);
    };
    if (!refine) {
        add(0);
        add(-early);
        add((late - early) / 2);
        add(late);
    } else {
        for (int k : {1, 2, 4, 5})
            add(-early + static_cast<int>(std::lround((early + late) * k / 6.0)));
    }
}

// Compare the first observable movement with the skip trial. A press that
// changes movement immediately is an early timing, not a queued jump.
struct BufferCheck {
    int effect = -1;
    bool consistent = true, observed = false;
    double start = 0;
    bool joining = false;
    int changedAt = -1;
    bool delayed() const { return changedAt >= 0 && changedAt > static_cast<int>(start) + 1; }
    std::size_t previous = 0;
    int firstCompared=-1, lastCompared=-1;
    bool contiguous=true;
    bool unchanged(double press,double release,int through) const {
        return effect<0 && contiguous && firstCompared==int(press)+1 &&
               lastCompared>=through && through>int(release);
    }
    void omitted(int tick, bool same) {
        if(firstCompared<0) firstCompared=tick;
        else if(lastCompared+1!=tick) contiguous=false;
        lastCompared=tick;
        if (!same && effect < 0) effect = tick;
    }
    void held(int tick, bool same) {
        if (tick < static_cast<int>(start)) return;
        if (!same) {
            if (changedAt < 0) changedAt = tick;
            consistent = false;
        }
        if (tick == effect) observed = true;
    }
    bool confirmed(bool survived) const {
        return survived && effect >= 0 && observed && consistent;
    }
};
template<class Inputs>
double earlyHold(Inputs const& inputs, std::size_t index) {
    auto const& press = inputs[index];
    if (!press.down || press.button != 1 || press.time < 2) return 0;
    double start = std::max(1., press.time - 6.0);
    for (auto k = index; k-- > 0;) {
        auto const& prev = inputs[k];
        if (prev.p1 != press.p1 || prev.button != press.button) continue;
        if (prev.down) return 0;
        start = std::max(start, std::floor(prev.time) + 1.0);
        break;
    }
    return press.time - start >= 2.0 ? start : 0;
}
// Remove only the intervening release and re-press of this same button.
template<class Inputs>
bool joinHold(Inputs const& inputs, std::size_t index, BufferCheck& b) {
    auto const& press = inputs[index];
    if (press.button != 1 || !press.down) return false;
    auto k = index;
    while (k > 0) {
        auto const& up = inputs[--k];
        if (up.p1 != press.p1 || up.button != press.button) continue;
        if (up.down || up.time > press.time) return false;
        for (auto j = k; j > 0;) {
            auto const& prev = inputs[--j];
            if (prev.p1 != press.p1 || prev.button != press.button) continue;
            if (!prev.down) return false;
            b.previous = k;
            b.joining = true;
            b.start = up.time;
            return true;
        }
        return false;
    }
    return false;
}

inline bool showRings(bool editor, bool enabledInEditor, bool replay, bool analyzing, bool projection) {
    return !analyzing && !projection && (editor ? enabledInEditor : replay);
}

// A short tap is one physics tick, or one CBF step for sub-tick holds.
inline double shorterRelease(double press, double release, int div) {
    double tap = press + (release-press > 1. ? 1. : 1./std::max(1,div));
    return tap + 1.e-7 < release ? tap : 0.;
}
// Keep replay inputs intact. Only exclude edges straddling a restore
// when the two sides cannot be separated by a full physics tick.
template<class Inputs,class Edge>
void markSeam(Inputs& inputs,Edge& edge,int at,std::size_t prefix) {
    if(!inputs.empty()) edge.time=std::max(edge.time,inputs.back().time);
    if(at<0 || edge.time>at+2.) return;
    for(auto i=inputs.size();i>0;--i) {
        auto& prev=inputs[i-1];
        if(edge.time-prev.time>1.+1.e-7) break;
        if(prev.p1!=edge.p1 || prev.button!=edge.button) continue;
        if(i<=prefix && prev.down!=edge.down) prev.practiceSeam=edge.practiceSeam=true;
        break;
    }
}
struct Probe { int press, release, until; bool p1=true; int again=0; bool interrupt=false;
    std::size_t omit=0,other=0; // one-based indices of a pair of opposite edges
};
// Only insert a tap when the selected player's jump button is free. Vary the hold on longer gaps.
template<class Inputs>
std::vector<Probe> probes(Inputs const& inputs, int end,bool p1=true) {
    std::vector<Probe> out;
    int start = 1, heldFrom=-1;
    auto gap = [&](int stop) {
        if (start < 0 || stop - start < 16) return;
        int length = stop - start;
        if(length<48) {
            int press=start+length/2-2;
            out.push_back({press,press+4,std::min(end,stop+60),p1});
            return;
        }
        int n = std::clamp((length + 19) / 20, 3, 96);
        for (int i = 0; i < n; ++i) {
            int press = start + 1 + static_cast<int>((length - 9.0) * i / (n - 1));
            int until = std::min(end, stop + 60);
            out.push_back({press, press + 4, until,p1});
            if (i % 3 == 1 && press + 32 < stop)
                out.push_back({press, press + 32, until,p1});
            // Two inputs can reach a second platform or orb that no single tap reaches.
            if(i%3==0 && press+64<stop)
                out.push_back({press,press+5,until,p1,press+56});
            if(i%4==2 && press+80<stop)
                out.push_back({press,press+72,until,p1});
        }
    };
    for (auto const& in : inputs) {
        if (in.p1!=p1 || in.button != 1) continue;
        int tick = static_cast<int>(in.time);
        if (in.down) {
            gap(std::min(tick, end));
            start = -1;
            heldFrom=tick;
        } else {
            if(heldFrom>=0 && tick<=end && tick-heldFrom>=72) {
                int at=heldFrom+(tick-heldFrom)/3;
                out.push_back({at,at+16,std::min(end,tick+60),p1,0,true});
            }
            heldFrom=-1;
            start=tick+1;
        }
    }
    gap(end);
    return out;
}

// Map-only probes explore omissions and joined holds without measuring
// timing offsets, constructing a Search or producing a window result.
template<class Inputs>
void addMapBranches(std::vector<Probe>& out, Inputs const& inputs,int end,bool two) {
    std::size_t last[2]{};
    for(std::size_t i=0;i<inputs.size();++i) {
        auto const& b=inputs[i];
        if(b.button!=1 || (!two && !b.p1) || b.time>=end) continue;
        auto& prev=last[b.p1?0:1];
        if(prev) {
            auto const& a=inputs[prev-1];
            if(a.down!=b.down && a.time>=1 && b.time>=a.time) {
                int start=int(a.time),stop=int(std::ceil(b.time));
                out.push_back({start,stop,std::min(end,stop+144),b.p1,0,false,prev,i+1});
            }
        }
        prev=i+1;
    }
    std::stable_sort(out.begin(),out.end(),[](auto const& a,auto const& b){return a.press<b.press;});
}

// Before sorting, a timing edit preserves the index of every input.
// A deletion keeps the suffix aligned from the end.
template<class Inputs>
double lastChange(Inputs const& a, Inputs const& b, double base) {
    auto i = a.size(), j = b.size();
    while (i && j) {
        auto const& x = a[i-1];
        auto const& y = b[j-1];
        if (x.time != y.time || x.down != y.down || x.p1 != y.p1 || x.button != y.button) break;
        --i;
        --j;
    }
    if (i) base = std::max(base, a[i-1].time);
    for (decltype(j) k = 0; k < j; ++k) base = std::max(base, b[k].time);
    return base;
}
}
