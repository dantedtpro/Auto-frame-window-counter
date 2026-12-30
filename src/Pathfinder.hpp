#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstddef>
#include <set>
#include <map>
#include <numeric>
#include <vector>

namespace afw::route {
using Events=std::vector<int>; // alternating jump edges, in 240 Hz ticks
using Clock=std::chrono::steady_clock;
constexpr int minEdge=12, minPress=32;

// Observational only. No GD pointers, allocations or replay decisions.
struct Live {
    struct Point {float x=0,y=0;int tick=0;bool cut=false;};
    struct Trail {
        std::array<Point,96> samples{};
        int first=0,count=0;
        Point const& at(int i) const {return samples[(first+i)%int(samples.size())];}
        void add(float x,float y,int tick,bool warp) {
            if(!std::isfinite(x) || !std::isfinite(y)) return;
            if(count) {
                auto& prev=samples[(first+count-1)%int(samples.size())];
                if(tick==prev.tick) {prev.cut|=warp;return;}
                if(!warp && tick>prev.tick && tick-prev.tick<3) return;
                warp|=tick<prev.tick || tick-prev.tick>4 || std::abs(x-prev.x)>40 || std::abs(y-prev.y)>40;
            }
            if(count==int(samples.size())) {first=(first+1)%int(samples.size());--count;}
            samples[(first+count++)%int(samples.size())]={x,y,tick,warp};
        }
    };
    bool enabled=false,second=false,impact=false;
    int attempt=0,failedAt=-1,object=0;
    Trail current[2],failed;
    Point contact;
    void begin(int n) {
        attempt=n;
        for(auto& path:current) path.first=path.count=0;
    }
    void collision(bool p2,int id,int tick,float x,float y) {
        if(!enabled) return;
        second=p2;object=id;failedAt=tick;
        failed=current[p2];
        impact=std::isfinite(x) && std::isfinite(y);
        contact={x,y,tick,false};
    }
};

inline bool human(Events const& e) {
    if(e.size()>20000) return false;
    // Reject a repeating two-click cycle with alternating intervals too.
    for(std::size_t i=12;i<e.size();i+=2) {
        bool loop=true;
        for(std::size_t j=i-7;j<=i;++j)
            if(std::abs((e[j]-e[j-1])-(e[j-4]-e[j-5]))>1) {loop=false; break;}
        if(loop) return false;
    }
    int repeated=0, cadence=0;
    for(std::size_t i=0;i<e.size();++i) {
        if(e[i]<1 || (i && e[i]-e[i-1]<minEdge)) return false;
        if(i>=2 && i%2==0 && e[i]-e[i-2]<minPress) return false;
        if(i>=4 && e[i]-e[i-2]==e[i-2]-e[i-4]) ++repeated;
        else repeated=0;
        if(i>=4 && i%2==0) {
            int diff=(e[i]-e[i-2])-(e[i-2]-e[i-4]);
            cadence=std::abs(diff)<=1 ? cadence+1 : 0;
        }
        if(repeated>=6 || cadence>=4) return false;
    }
    return true;
}

// The constraints in human() are prefix-closed. A bad late spam burst
// should not discard a long usable opening from the guide.
inline Events usablePrefix(Events e) {
    if(human(e)) return e;
    std::size_t lo=0,hi=e.size();
    while(lo+1<hi) {
        auto mid=(lo+hi)/2;
        if(human(Events(e.begin(),e.begin()+mid))) lo=mid;
        else hi=mid;
    }
    e.resize(lo);
    return e;
}

// Repair the guide only. A run of rapid taps becomes a mechanical train
// after enforcing the spacing limits. Keep later landmarks instead of
// discarding everything after the first rejected cadence. Only the last
// 13 edges can participate in a new rhythm violation.
inline Events fitGuide(Events const& source) {
    if(human(source)) return source;
    Events fitted;
    fitted.reserve(std::min<std::size_t>(source.size(),20000));
    Events tail;
    tail.reserve(16);
    for(int original:source) {
        auto n=fitted.size();
        if(n==20000 || original<=0 || original>100000000) break;
        int first=n ? fitted.back()+minEdge : 1;
        if(n>=2 && n%2==0) first=std::max(first,fitted[n-2]+minPress);
        int target=std::max(first,original);
        auto start=n>12 ? (n-12)/2*2 : 0;
        tail.assign(fitted.begin()+start,fitted.end());
        tail.push_back(target);
        for(int j=0;j<=24;++j) {
            int at=target+(j%2 ? -(j+1)/2 : j/2);
            if(at<first) continue;
            tail.back()=at;
            if(human(tail)) {fitted.push_back(at);break;}
        }
        if(fitted.size()==n) break;
    }
    return human(fitted)?fitted:usablePrefix(fitted);
}

// A forward-only adjustment shifts the entire debt onto the last tap
// of a burst. Compute the smallest symmetric radius admitting the spacing
// constraints, then project each command into its feasible interval.
// Cadence filtering still runs afterwards and may need a few more ticks.
inline Events balancedGuide(Events const& raw) {
    if(human(raw)) return raw;
    if(raw.size()>20000 || std::any_of(raw.begin(),raw.end(),[](int t){return t<1 || t>100000000;})) return {};
    Events latest=raw;
    for(auto i=raw.size();i-->0;) {
        if(i+1<raw.size()) latest[i]=std::min(latest[i],latest[i+1]-minEdge);
        if(i%2==0 && i+2<raw.size()) latest[i]=std::min(latest[i],latest[i+2]-minPress);
    }
    int radius=std::max(0,1-latest.front());
    for(std::size_t i=0;i<raw.size();++i)
        radius=std::max(radius,(raw[i]-latest[i]+1)/2);
    Events e;
    e.reserve(raw.size());
    for(std::size_t i=0;i<raw.size();++i) {
        int lo=i?e.back()+minEdge:1;
        if(i>=2 && i%2==0) lo=std::max(lo,e[i-2]+minPress);
        e.push_back(std::clamp(raw[i],lo,latest[i]+radius));
    }
    return fitGuide(e);
}

// Measured advances after the initial seed. A plateau has no finite ETA.
struct Trend {
    double first=0, last=0, initial=0, best=0, resumed=0;
    int advances=0;
    bool started=false;
    void observe(double seconds,double fraction) {
        if(!std::isfinite(fraction) || (started && fraction<best+.0001)) return;
        if(!started) {
            started=true; first=resumed=seconds; initial=fraction;
        } else {
            if(stalled(seconds)) {resumed=seconds; advances=0;}
            ++advances;
        }
        best=fraction;
        last=seconds;
    }
    bool stalled(double now) const {return now-last>=12.;}
    double estimate(double now) const {
        if(!started || stalled(now) || now-resumed<6. || advances<2 || best-initial<.002) return 0.;
        // Cumulative elapsed time includes unsuccessful attempts and plateaus.
        return (now-first)*(1.-best)/(best-initial);
    }
};

struct Flight {
    int start=-1;
    // Keep the longest contiguous suffix within one vertical unit.
    struct Sample {int tick; float y;};
    std::array<Sample,98> history{};
    int head=0,count=0;
    float lo=0,hi=0;
    bool flat(int tick,float y,bool ship) {
        if(!ship) { start=-1; head=count=0; return false; }
        if(count && history[(head+count-1)%98].tick==tick) return tick-start>=96;
        if(count>=97) {head=(head+1)%98; --count;}
        if(!count) lo=hi=y;
        history[(head+count++)%98]={tick,y};
        lo=std::min(lo,y); hi=std::max(hi,y);
        if(hi-lo>1.f) {
            lo=hi=y;
            int keep=1;
            for(;keep<count;++keep) {
                float v=history[(head+count-1-keep)%98].y;
                if(std::max(hi,v)-std::min(lo,v)>1.f) break;
                lo=std::min(lo,v); hi=std::max(hi,v);
            }
            head=(head+count-keep)%98;
            count=keep;
        }
        start=history[head].tick;
        return tick-start>=96;
    }
};

// A nominal solution must survive each adjacent timing independently.
// Keep the last successful prefix only while all commands in its horizon match.
struct Tolerance {
    static constexpr int offsets[]={-2,2,-1,1};
    Events base, previous;
    std::size_t index=0, passed=0;
    int variant=0;
    bool active() const {return index<base.size();}
    int until() const {return base[index]+144;}
    void begin(Events const& e) {
        auto mismatch=std::mismatch(e.begin(),e.end(),previous.begin(),previous.end());
        auto common=std::size_t(mismatch.first-e.begin());
        int boundary=std::min(common<e.size()?e[common]:1000000000,
                              common<previous.size()?previous[common]:1000000000);
        index=0;
        while(index<std::min(common,passed) && e[index]+147<boundary) ++index;
        base=previous=e;
        passed=index;
        variant=0;
    }
    bool trial(Events& e) const {
        e=base;
        e[index]+=offsets[variant];
        return e[index]>=1 && (!index || e[index]>e[index-1]) &&
               (index+1==e.size() || e[index]<e[index+1]);
    }
    void advance() {
        if(++variant==4) {variant=0; passed=++index;}
    }
};

struct Node {
    Events edges;
    int death=0, cursor=0, margin=0;
    bool airborne=false;
    int stagnant=0;
    double load=0;
    int transition=-1;
    int rewindIndex=0, reachedAt=0, scan=0;
    // Prefer a comfortable entry before comparing recent input density.
    void measureLoad() {
        load=0;
        for(std::size_t i=edges.size();i>0;--i) {
            int age=death-edges[i-1];
            if(age>=144) break;
            double cost=(i%2 ? 5. : 1.);
            if(i>=3 && i%2 && edges[i-1]-edges[i-3]<48) cost+=5.;
            load+=cost*(144-age)/144.;
        }
    }
    double score() const {
        return death + margin*24. - cursor*1.5 - stagnant*27. - load;
    }
};

// Intern exact blocks of 32 edges. Long routes share almost all blocks,
// so extending a 900-edge path no longer flushes all search history
// every 1,666 attempts. Zero padding is unique because ticks start at 1.
struct History {
    using Block=std::array<int,32>;
    std::map<std::pair<unsigned,Block>,unsigned> blocks;
    std::set<std::pair<unsigned,unsigned>> ends;
    // Cache the exact path through the prefix tree. Reuse whole unchanged
    // blocks only. The partially filled last block is always interned again.
    Events previous;
    unsigned lastId=0;
    std::vector<unsigned> chain{0};
    unsigned intern(Events const& e,std::size_t n) {
        auto count=std::min(n,previous.size());
        auto common=std::size_t(std::mismatch(e.begin(),e.begin()+count,previous.begin()).first-e.begin());
        if(common==n && n==previous.size()) return lastId;
        auto start=common/32*32;
        chain.resize(start/32+1);
        previous.resize(start);
        previous.insert(previous.end(),e.begin()+start,e.begin()+n);
        unsigned id=chain.back();
        for(std::size_t i=start;i<n;i+=32) {
            Block b{};
            auto length=std::min<std::size_t>(32,n-i);
            std::copy_n(e.begin()+i,length,b.begin());
            id=blocks.try_emplace(std::make_pair(id,b),unsigned(blocks.size()+1)).first->second;
            if(length==32) chain.push_back(id);
        }
        return lastId=id;
    }
    bool add(Events const& e,unsigned context=0) {return ends.emplace(context,intern(e,e.size())).second;}
};

// A timing result covers exactly the commands through its horizon, in
// both lanes. No reuse across jobs, failed branches, or final verification.
struct TimingCache {
    History lanes[2];
    std::map<std::pair<unsigned,unsigned>,int> passed;
    auto key(Events const& a,Events const& b,int through) {
        auto lane=[&](int i,Events const& e) {
            auto n=std::upper_bound(e.begin(),e.end(),through)-e.begin();
            return lanes[i].intern(e,std::size_t(n));
        };
        return std::pair{lane(0,a),lane(1,b)};
    }
    bool known(Events const& a,Events const& b,int through) {
        if(lanes[0].blocks.size()+lanes[1].blocks.size()>64000) *this={};
        auto it=passed.find(key(a,b,through));
        return it!=passed.end() && it->second>=through;
    }
    void remember(Events const& a,Events const& b,int through) {
        auto& end=passed[key(a,b,through)];
        end=std::max(end,through);
    }
};

// Expand near a failed collision, keeping alternative prefixes for backtracking.
// Adjacent offsets probe timing tolerance using the same GD simulation.
struct Planner {
    std::vector<Node> beam;
    History visited,partners;
    unsigned context=0;
    void otherTrack(Events const& other) {
        if(partners.blocks.size()>48000) {partners={};visited={};}
        context=partners.intern(other,other.size());
    }
    Events current, center, guide;
    struct Rejected {
        Events inputs;
        int through;
    };
    std::deque<Rejected> rejected;
    // Only cache failures confirmed from zero on single-track runs. A later
    // suffix cannot change a collision that already occurred.
    void rejectPrefix(Events const& base,int tick) {
        auto end=std::upper_bound(base.begin(),base.end(),tick);
        if(end==base.begin()) return;
        if(rejected.size()>=32) rejected.pop_front();
        rejected.push_back({Events(base.begin(),end),tick});
    }
    bool blocked(Events const& e) const {
        for(auto const& bad:rejected) {
            auto n=bad.inputs.size();
            if(e.size()<n || (e.size()>n && e[n]<=bad.through) || e[n-1]!=bad.inputs.back()) continue;
            if(std::equal(bad.inputs.begin(),bad.inputs.end(),e.begin())) return true;
        }
        return false;
    }
    // If a shifted input died at D, every proposed centre which must
    // test that same input through D is unsafe. A changed suffix before
    // D is never pruned. Only call after confirming from the start.
    void rejectTiming(Events const& trial,std::size_t i,int death) {
        if(i>=trial.size() || death<trial[i]) return;
        auto prefix=Events(trial.begin(),std::upper_bound(trial.begin(),trial.end(),death));
        for(int d : {0,-1,1,-2,2}) {
            int centre=trial[i]+d;
            if(centre<1 || centre>death || centre+144<death) continue;
            prefix[i]=centre;
            if(human(prefix)) rejectPrefix(prefix,death);
        }
    }
    std::vector<Node> fallback;
    // The beam can evict a useful entrance before a two-edge timing
    // combination ever improves the death tick. Keep one independent seed.
    Events entrance;
    int jointAt=0,cell=0,roll=0,lastWide=-1;
    // Relative offsets of recent successful holds. They are suggestions
    // only: every new application goes through the ordinary GD trials.
    std::deque<std::pair<int,int>> patterns;
    int pattern=0;
    void savePattern(Events const& e) {
        if(!jointAt) return;
        auto n=std::size_t(std::lower_bound(e.begin(),e.end(),jointAt)-e.begin());
        if(n<2 || n%2 || e[n-2]<jointAt-192) return;
        auto pair=std::pair{jointAt-e[n-2],jointAt-e[n-1]};
        std::erase(patterns,pair);
        patterns.push_front(pair);
        if(patterns.size()>5) patterns.pop_back();
    }
    bool reusePattern() {
        if(patterns.empty() || pattern>=int(patterns.size())*9) return false;
        constexpr int changes[][2]={{0,0},{-4,-4},{4,4},{-4,0},{4,0},{0,-4},{0,4},{-4,4},{4,-4}};
        auto [a,b]=patterns[pattern%patterns.size()];
        auto shift=changes[pattern++/patterns.size()];
        int press=jointAt-a+shift[0],release=jointAt-b+shift[1];
        auto end=std::upper_bound(entrance.begin(),entrance.end(),press-minEdge);
        auto n=std::size_t(end-entrance.begin()) & ~std::size_t{1};
        Events e(entrance.begin(),entrance.begin()+n);
        e.push_back(press);e.push_back(release);
        if(!accept(std::move(e))) return false;
        edit=int(n);parentTick=jointAt;parentDepth=0;parentCursor=80;
        return true;
    }
    static constexpr int side=39;
    // Stratify both axes. Each pass pairs every press cell with a different
    // release cell. All pairs are covered once in 39 passes, in bounded slices.
    bool jointSweep(int& budget) {
        while(cell<side*side && budget>0) {
            --budget;
            int k=cell++, x=(k%side*17+5)%side, y=(x*11+k/side*16+3)%side;
            int press=jointAt-3-x*5,release=jointAt-3-y*5;
            if(press<1 || release-press<minEdge) continue;
            auto end=std::upper_bound(entrance.begin(),entrance.end(),press-minEdge);
            auto keep=std::size_t(end-entrance.begin()) & ~std::size_t{1};
            if(keep && press-entrance[keep-2]<minPress) continue;
            Events e(entrance.begin(),entrance.begin()+keep);
            e.push_back(press);e.push_back(release);
            if(!accept(std::move(e))) continue;
            edit=int(keep);parentTick=jointAt;parentDepth=0;parentCursor=80;
            return true;
        }
        return false;
    }
    // Variable-length rollouts, with a progressively earlier restart.
    // The anchor is an input prefix, never a copied or approximate GD state.
    bool rollout() {
        unsigned n=unsigned(roll++);
        int reach=std::min(1440,144+int(n/6)*48);
        int first=std::max(1,jointAt-48-int((n*73+13)%reach));
        auto end=std::upper_bound(entrance.begin(),entrance.end(),first-minEdge);
        Events e(entrance.begin(),end);
        int changed=int(e.size());
        unsigned r=0x9e3779b9u*(n+1);
        for(int t=first;t<jointAt+48 && e.size()<20000;) {
            if(e.size()>=2 && e.size()%2==0) t=std::max(t,e[e.size()-2]+minPress);
            e.push_back(t);
            r^=r<<13;r^=r>>17;r^=r<<5;
            t+=minEdge+int(r%(n%3==0?61:25));
        }
        if(changed>=int(e.size()) || !accept(std::move(e))) return false;
        edit=changed;parentTick=jointAt;parentDepth=0;parentCursor=80;
        return true;
    }
    bool guided=false;
    // Spread flight and ground starts across different lead times.
    // Focus on the last useful approach when the next obstacle behaves
    // similarly. An unsuccessful local sample falls through to the beam.
    int furthest=0;
    int lastGain=0;
    // Re-open an earlier approach after a plateau instead of spending the
    // entire beam on edits just before the same obstacle.
    bool retreat() {
        if(fallback.empty() || trials-lastGain<48 || (trials-lastGain)%12!=0) return false;
        int k=(trials-lastGain)/12;
        auto& n=fallback[(k/4)%fallback.size()];
        if(n.edges.empty()) return false;
        int at=n.death-48-(k*43)%480;
        if(at<1) return false;
        auto e=n.edges;
        while(!e.empty() && e.back()>at-minEdge) e.pop_back();
        edit=int(e.size());
        e.push_back(at);
        if(edit%2==0) e.push_back(at+minEdge+(k*17)%52);
        parentTick=at;parentDepth=0;parentCursor=80;
        return accept(std::move(e));
    }
    // Rejoin a recorded suffix only at a matching button state. Keep the
    // unassisted candidate too if the recording fails further ahead.
    bool resume(Events e) {
        if(guide.empty() || e.empty()) return false;
        auto first=std::upper_bound(guide.begin(),guide.end(),parentTick);
        while(first!=guide.end() && ( (*first-e.back()<minEdge) ||
              (std::size_t(first-guide.begin())%2 != e.size()%2) ||
              (e.size()>=2 && e.size()%2==0 && *first-e[e.size()-2]<minPress))) ++first;
        if(first==guide.end()) return false;
        auto count=std::size_t(guide.end()-first);
        if(e.size()+count>20000) return false;
        e.reserve(e.size()+count);
        for(;first!=guide.end();++first) e.push_back(*first);
        return accept(std::move(e));
    }
    int parentTick=0, edit=-1, check=0, target=0, margin=0;
    bool flying=false;
    int trials=0, parentDepth=0, parentCursor=0;
    int learned[2]{}, lastLead=0;
    bool lastAir=false;
    // The first sweep samples one point in every five-tick interval.
    // A second pass tries holding through the collision. Wider sweeps
    // and single-tick changes remain available after this pass.
    bool explore(Node& n,int& budget) {
        int span=std::min(n.death-1,192);
        int cells=(span+4)/5;
        if(!cells) return false;
        while(n.scan<2*cells+1 && budget>0) {
            --budget;
            int k=n.scan++;
            int lead=learned[n.airborne];
            if(k) {
                int slot=(k-1)%cells;
                // A coprime step visits every cell once before repeating.
                int stride=std::max(1,int(cells*.382));
                while(std::gcd(stride,cells)>1) ++stride;
                lead=std::min(span,3+5*((slot*stride+(n.airborne?3:5))%cells));
            }
            if(lead<=0 || lead>span) continue;
            int at=n.death-lead;
            auto e=n.edges;
            while(!e.empty() && e.back()>at-minEdge) e.pop_back();
            int j=int(e.size());
            e.push_back(at);
            if(j%2==0 && k<=cells) {
                int duration=n.airborne ? 12+(lead*7+at)%27 : 16+(at+lead*3)%19;
                e.push_back(at+duration);
            }
            if(!accept(std::move(e))) continue;
            edit=j; parentTick=n.death; parentDepth=0; parentCursor=80;
            lastLead=lead;lastAir=n.airborne;
            return true;
        }
        return false;
    }
    static constexpr int width=28;
    bool accept(Events e) {
        if(blocked(e) || !human(e) || !visited.add(e,context)) return false;
        // Bound pathological memory use. Retain the active frontier on
        // rollover, including the candidate just accepted.
        if(visited.blocks.size()>300000 || visited.ends.size()>300000) {
            visited={};
            visited.add(e,context);
        }
        current=std::move(e);
        return true;
    }
    void push(Events e,int tick,bool air,int safety,int stagnant=0) {
        if(tick<2) return;
        if(tick>furthest) {furthest=tick;lastGain=trials;}
        while(!e.empty() && e.back()>=tick) e.pop_back();
        if(tick>jointAt) {
            if(tick>=jointAt+36 && (cell>0 || !patterns.empty())) savePattern(e);
            jointAt=tick;entrance=e;cell=roll=pattern=0;
        }
        for(auto& n:beam) if(n.death==tick && n.edges==e) {
            n.margin=std::max(n.margin,safety);
            n.stagnant=std::min(n.stagnant,stagnant);
            return;
        }
        // Do not let variants dying on the same obstacle evict the whole frontier.
        if(stagnant && std::count_if(beam.begin(),beam.end(),[&](auto const& n){
            return n.stagnant && std::abs(n.death-tick)<=3;
        })>=4) return;
        if(!stagnant && (fallback.empty() || tick>fallback.back().death+24)) {
            if(fallback.size()>=4) fallback.erase(fallback.begin());
            fallback.push_back({e,tick,0,safety,air,0});
            fallback.back().reachedAt=trials;
        }
        beam.push_back({std::move(e),tick,0,safety,air,stagnant});
        beam.back().measureLoad();
        if(beam.size()>width) beam.erase(std::min_element(beam.begin(),beam.end(),
            [](auto const& a,auto const& b){return a.score()<b.score();}));
    }
    // A collision may be caused by the approach several jumps earlier.
    // Shift one earlier hold as a unit, keeping later inputs unchanged.
    // Interleave with local edits, without displacing their search budget.
    bool earlier(Node& n) {
        constexpr int shifts[]={-4,4,-10,10,-2,2};
        int presses=(int(n.edges.size())+1)/2;
        int depth=std::min(presses-1,12);
        while(n.rewindIndex<depth*6) {
            int i=n.rewindIndex++;
            int back=1+(i/2)%depth;
            int j=2*(presses-1-back);
            int delta=shifts[2*(i/(2*depth))+i%2];
            auto e=n.edges;
            e[j]+=delta;
            if(j+1<int(e.size())) e[j+1]+=delta;
            if(!accept(std::move(e))) continue;
            edit=j;
            parentTick=n.death;
            parentDepth=0;
            parentCursor=80;
            return true;
        }
        return false;
    }
    // A sequence of changing holds can cross a flight corridor where no
    // single change improves the frontier. Vary the entry, duty and phase
    // together. The same human and timing checks apply to these candidates.
    bool corridor(Node const& n,int k) {
        int start=std::max(1,n.death-72-(k*37)%240);
        auto e=n.edges;
        while(!e.empty() && e.back()>start-minEdge) e.pop_back();
        edit=int(e.size());
        for(int at=start,j=0;at<n.death+64;++j) {
            e.push_back(at);
            int bias=(k/3)%9-4;
            int duration=20+(k*13+j*7+j*j)%15+(e.size()%2?bias:-bias);
            at+=duration;
        }
        parentTick=n.death;parentDepth=0;parentCursor=80;
        return accept(std::move(e));
    }
    // Vary two holds jointly. Changing either one alone can fail on
    // the same obstacle, leaving a greedy search with no better parent.
    int coupledCursor=0,lastCoupled=-1;
    bool coupled(Node const& n) {
        auto presses=int((n.edges.size()+1)/2);
        if(presses<2) return false;
        static constexpr int shifts[]={-3,3,-6,6,-1,1,-10,10,-16,16};
        for(int attempt=0;attempt<4;++attempt) {
            int k=coupledCursor++;
            int a=2*(presses-2-(k/100)%std::min(presses-1,5)), b=2*(presses-1);
            auto e=n.edges;
            int first=shifts[k%10],last=shifts[(k%10+1+k/10)%10];
            e[a]+=first;
            e[a+1]+=first;
            e[b]+=last;
            if(b+1<int(e.size())) e[b+1]+=last;
            if(!accept(std::move(e))) continue;
            edit=a;parentTick=n.death;parentCursor=80;parentDepth=0;
            return true;
        }
        return false;
    }
    bool yielded=false;
    bool next(int budget=1000000) {
        yielded=false;
        lastLead=0;
        if(budget>0 && trials-lastGain>=1 && trials%3==1 && reusePattern()) return true;
        if(jointAt && trials-lastGain>=80 && lastWide!=trials) {
            if(trials%13==0 && rollout()) {lastWide=trials;return true;}
            if(trials%4!=1 && jointSweep(budget)) {lastWide=trials;return true;}
            if(budget<=0) {yielded=true;return false;}
            lastWide=trials;
        }
        if(!fallback.empty() && trials-lastGain>=20 && trials%4==0 && trials%5!=2 && lastCoupled!=trials) {
            lastCoupled=trials;
            if(coupled(fallback.back())) return true;
        }
        if(trials-lastGain>=96 && retreat()) return true;
        static constexpr int ground[]={30,44,18,56,10,68,24,36,5,80,14,50,96,62,21,115};
        static constexpr int flight[]={18,28,12,40,54,8,22,33,48,65,4,80,15,36,60,100};
        static constexpr int fine[]={-4,4,-9,9,-16,16,-25,25,-1,1,-2,2,-6,6,-12,12};
        // Try coordinated press/release changes before exhaustively
        // sweeping single edges. This can clear two close obstacles even
        // if editing only the first still dies at the original collision.
        while(!beam.empty() || !fallback.empty()) {
            if(budget--<=0) {yielded=true;return false;}
            // Spend most of the first pass on the furthest independent
            // branch. Do not let a pile of same-death variants starve it.
            if(!fallback.empty()) {
                auto& n=fallback.back();
                int age=trials-n.reachedAt;
                if(n.airborne && age>=8 && age%5==3 && corridor(n,age/5)) return true;
                if((age==0 && learned[n.airborne] && n.scan==0) ||
                   (age>=2 && age%5!=2 && age%8!=3)) {
                    if(explore(n,budget)) return true;
                    if(budget<=0 && n.scan<2*((std::min(n.death-1,192)+4)/5)+1) {
                        yielded=true;return false;
                    }
                }
            }
            if(!fallback.empty() && (beam.empty() || (trials-fallback.back().reachedAt>=12 && trials%5==2))
                && earlier(fallback.back())) return true;
            if(!fallback.empty() && (beam.empty() ||
               (fallback.back().cursor<48 && trials%4==3))) {
                auto& n=fallback.back();
                int i=n.cursor++;
                if(i>=384) {fallback.pop_back(); continue;}
                parentTick=n.death; parentDepth=0; parentCursor=80;
                int gap=32+(i/8*17)%65;
                int at=n.death-gap-6-(i%8)*7-(i/64)*2;
                if(at<1) continue;
                auto e=n.edges;
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                if(e.size()%2) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                e.push_back(at+12+(i*7)%(gap-23));
                e.push_back(at+gap);
                if(i%2) e.push_back(at+gap+14+i%21);
                if(accept(std::move(e))) return true;
                continue;
            }
            auto it=std::max_element(beam.begin(),beam.end(),
                [](auto const& a,auto const& b){return a.score()<b.score();});
            if(it->cursor>= (it->stagnant ? 32 : 464)+(it->transition>=0?12:0)) {beam.erase(it); continue;}
            int k=it->cursor++;
            bool approach=it->transition>=0 && k>=12 && k<24;
            if(it->transition>=0 && k>=24) k-=12;
            parentCursor=k;
            auto e=it->edges;
            parentTick=it->death;
            parentDepth=it->stagnant;
            // Change the approach to a forced movement, not just the exit.
            // Longer robot holds and dash entries can start before the
            // normal collision-centred sweep.
            if(approach) {
                static constexpr int leads[]={24,48,72,96,144,208};
                int at=it->transition-leads[(k-12)/2];
                if(at<1) continue;
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                if(edit%2==0 && k%2==0)
                    e.push_back(at+std::max(minEdge,it->transition-at-8));
            } else if(k>=80) {
                // Sweep all missing one-tick offsets. Replace the tail rather
                // than stacking another correction on the same failed jump.
                int lead=1+(((k-80)/2)*37)%192;
                int at=parentTick-lead;
                if(at<1) continue;
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                if(edit%2==0 && k%2==0) e.push_back(at+14+(lead*7)%23);
            } else if(k%3==1 && !e.empty()) {
                // Move the preceding edge, or its complete press/release pair.
                int j=int(e.size())-1;
                if(k>=49 && j%2==1) --j;
                int delta=fine[(k/3)%16];
                for(int i=j;i<int(e.size());++i) e[i]+=delta;
                edit=j;
            } else {
                int lead=(it->airborne?flight:ground)[(k/3)%16];
                if(k>=48) lead=1+(k-48)*3;
                int at=std::max(1,parentTick-lead);
                while(!e.empty() && e.back()>at-minEdge) e.pop_back();
                edit=int(e.size());
                e.push_back(at);
                if(edit%2==0 && k%3!=2)
                    e.push_back(at+12+(at+int(e.size())*7+k*11)%25);
            }
            if(e[edit]>=parentTick) continue;
            lastLead=edit%2==0 && e[edit]>0?parentTick-e[edit]:0;
            lastAir=it->airborne;
            if(k<48 && !guide.empty() && !guided && resume(e)) {
                --it->cursor;
                guided=true;
                return true;
            }
            guided=false;
            if(!accept(std::move(e))) continue;
            return true;
        }
        if(jointAt && trials>=80 && cell<side*side) {
            if(jointSweep(budget)) return true;
            yielded=cell<side*side;
        }
        return false;
    }
    void failed(int tick,bool air) {
        if(edit>=0 && tick>=parentTick+48 && lastLead>0 && lastLead<=192)
            learned[lastAir]=lastLead;
        if(edit<0 || tick<parentTick+36 || std::size_t(edit)>=current.size()) {
            int depth=(edit<0 || tick>=parentTick+8) ? 0 : parentDepth+1;
            if((!depth || (depth<=2 && parentCursor<24)) && (edit<0 || tick>=parentTick-8))
                push(current,tick,air,0,depth);
            return;
        }
        center=current;
        target=tick;
        flying=air;
        check=1; margin=0;
    }
    bool probe() {
        while(check && check<=2) {
            auto e=center;
            int delta=check==1?-3:3;
            e[edit]+=delta;
            if(edit%2==0 && edit+1<int(e.size())) e[edit+1]+=delta;
            if(human(e)) {current=std::move(e);return true;}
            ++check;
        }
        if(check) {
            push(center,target,flying,margin);
            check=0;
        }
        return false;
    }
    int horizon() const {return std::min(parentTick+72,target-1);}
    // Always test both sides. A lucky offset must not bypass the other side.
    bool finishProbe(int tick) {
        if(tick<horizon()) return false;
        observed(true);
        return true;
    }
    void probeFailure(int tick,bool air) {
        if(tick>parentTick+8 && tick!=target) push(current,tick,air,0);
        observed(tick>horizon());
    }
    void observed(bool safe) {margin+=safe; ++check;}
};
}
