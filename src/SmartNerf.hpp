#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include <tuple>
#include <cstddef>
#include <optional>

namespace afw::nerf {
using std::size_t;
constexpr int radius=16;
struct Target {
    int uid;
    float x,y;
    int type=8;
    float sx=1,sy=1;
    bool scalable=true;
    bool operator==(Target const&)const=default;
};
struct Edit {
    std::vector<size_t> ids;
    int dx=0,dy=0,shrink=0;
    int split=0; // second object moves the other way
    int sign(size_t i) const {return split && ids.back()==i?-1:1;}
    // Total movement in hundredths of a unit. Scaling costs the inward
    // travel of both edges of a 30-unit spike along one axis.
    int cost() const {return int(ids.size())*(100*(std::abs(dx)+std::abs(dy))+30*shrink);}
};
inline std::vector<Edit> proposals(std::vector<Target> const& items) {
    std::vector<Edit> out;
    for(size_t i=0;i<items.size();++i) {
        std::vector<size_t> group{i};
        for(size_t j=i;j<items.size() && j<i+3;++j) {
            if(j!=i) {
                if(items[j].type!=items[i].type || items[j].y!=items[i].y || std::abs(items[j].x-items[j-1].x-30.f)>.01f) break;
                group.push_back(j);
            }
            for(int d=1;d<=8;++d) {
                for(int sign:{-1,1}) {
                    out.push_back({group,d*sign,0});
                    out.push_back({group,0,d*sign});
                }
            }
            if(i==j && items[i].scalable) for(int n:{5,10,15,20}) out.push_back({group,0,0,n});
        }
    }
    // Widen a two-sided gap symmetrically when a one-sided change fails.
    for(size_t i=0;i<items.size();++i) {
        for(int axis:{0,1}) {
            size_t best=items.size();
            float distance=201;
            for(size_t j=0;j<items.size();++j) {
                float x=items[j].x-items[i].x,y=items[j].y-items[i].y;
                if(axis) std::swap(x,y);
                if(x>12 && x<distance && std::abs(y)<=20) {best=j;distance=x;}
            }
            if(best!=items.size()) for(int d=1;d<=8;++d)
                out.push_back({{i,best},axis?0:-d,axis?-d:0,0,1});
        }
    }
    std::stable_sort(out.begin(),out.end(),[](auto const& a,auto const& b){
        return std::pair{a.cost(),a.ids.size()}<std::pair{b.cost(),b.ids.size()};
    });
    return out;
}

struct Window {
    int left=0,right=0;
    bool operator==(Window const&) const=default;
    int width()const{return 1+left+right;}
    bool preserves(Window other)const{return left>=other.left && right>=other.right;}
};
enum class Kind { Route, Shift, Boundary, Omit, Silence, Hold, Both, ShortHold, LateHold, Bypass };
struct Trial {Kind kind; size_t index; int delta=0; size_t neighbor=0;};
template<class Inputs> std::vector<size_t> neighbors(Inputs const& inputs,size_t focus) {
    std::vector<size_t> out{focus};
    for(bool p1:{true,false}) for(int button:{1,2,3}) {
        size_t prev=inputs.size(), next=inputs.size();
        for(size_t i=0;i<inputs.size();++i) {
            auto const& e=inputs[i];
            if(i==focus || !e.down || e.button!=button || e.p1!=p1) continue;
            if(e.time<inputs[focus].time) prev=i;
            else if(e.time==inputs[focus].time) out.push_back(i);
            else {next=i;break;}
        }
        if(prev<inputs.size()) out.push_back(prev);
        if(next<inputs.size()) out.push_back(next);
    }
    return out;
}

// Preserve both lanes. For a jump translate its release too. Never sort
// a crossed release through the next press, or change equal-time lane order.
template<class Inputs> bool build(Inputs const& src,Inputs& dst,Trial trial,int end) {
    dst=src;
    if(trial.kind==Kind::Route) return true;
    auto i=trial.index;
    if(i>=src.size() || !src[i].down) return false;
    auto const& e=src[i];
    if(trial.kind==Kind::Bypass) {
        if(trial.neighbor>=src.size()) return false;
        auto const& n=src[trial.neighbor];
        Inputs omitted;
        if(!build(src,omitted,{Kind::Omit,i},end)) return false;
        for(size_t k=0;k<omitted.size();++k) {
            auto const& q=omitted[k];
            if(q.time==n.time && q.p1==n.p1 && q.button==n.button && q.down)
                return build(omitted,dst,{Kind::Shift,k,trial.delta},end);
        }
        return false;
    }
    size_t release=src.size(),next=src.size();
    double prev=0;
    for(size_t k=0;k<src.size();++k) {
        if(src[k].p1!=e.p1 || src[k].button!=e.button) continue;
        if(k<i) prev=src[k].time;
        else if(k>i) {
            if(src[k].down) {next=k;break;}
            if(release==src.size()) release=k;
        }
    }
    if(trial.kind==Kind::Shift || trial.kind==Kind::Boundary) {
        double at=e.time+trial.delta;
        if(at<=prev || at>=end) return false;
        dst[i].time=at;
        if(release<src.size()) {
            if(!e.hold) dst[release].time+=trial.delta;
            double up=dst[release].time;
            if(up<=at || up>end || (next<src.size() && up>=src[next].time)) return false;
        } else if(next<src.size()) return false;
    } else if(trial.kind==Kind::Omit) {
        if(release<src.size()) dst.erase(dst.begin()+release);
        dst.erase(dst.begin()+i);
    } else {
        // Remove all local jump presses on this lane, including their
        // paired releases. Also try holding through the entire section.
        const double start=std::max(1.,e.time-(trial.kind==Kind::ShortHold?12.:trial.kind==Kind::LateHold?24.:48.)), stop=std::min(double(end),e.time+144.);
        dst.clear();
        for(auto const& q:src)
            if(q.button!=e.button || (q.p1!=e.p1 && trial.kind!=Kind::Both) || q.time<start)
                dst.push_back(q);
        for(bool lane:{e.p1,!e.p1}) {
            if(lane!=e.p1 && trial.kind!=Kind::Both) break;
            bool held=false;
            for(auto const& q:src)
                if(q.p1==lane && q.button==e.button && q.time<start) held=q.down;
            auto toggle=[&](double at,bool down){
                if(held==down) return;
                auto q=e;q.time=at;q.p1=lane;q.down=down;
                dst.push_back(q);held=down;
            };
            toggle(start,trial.kind==Kind::Hold || trial.kind==Kind::ShortHold || trial.kind==Kind::LateHold);
            toggle(stop,false);
            for(auto const& q:src)
                if(q.button==e.button && q.p1==lane && q.time>stop) toggle(q.time,q.down);
        }
    }
    std::stable_sort(dst.begin(),dst.end(),[](auto const& a,auto const& b){return a.time<b.time;});
    return true;
}

// Each step consumes exactly one independently simulated outcome.
enum class Verdict { More, Reject, Pass, Already, Invalid };
struct Audit {
    std::vector<size_t> keys;
    std::vector<Window> baseline, measured;
    std::vector<Trial> bypass;
    std::vector<bool> originalSkips;
    static constexpr Kind probes[]={Kind::Omit,Kind::Silence,Kind::Hold,Kind::Both,Kind::ShortHold,Kind::LateHold};
    size_t checks() const {return std::size(probes)+bypass.size();}
    int goal=5,side=-1,amount=1,skip=0;
    size_t row=0;
    bool final=false;
    Trial trial{Kind::Route,0};
    void start(bool prune=false) {
        measured.assign(keys.size(),{});
        bypass.clear();
        if(baseline.empty()) originalSkips.clear();
        side=-1;amount=1;skip=0;row=0;final=false;
        trial={Kind::Route,keys.front()};
        // A longer contiguous window must cross at least one original edge.
        if(prune && !baseline.empty())
            trial={Kind::Boundary,keys.front(),-baseline.front().left-1};
    }
    Verdict accept(bool survives) {
        bool original=baseline.empty();
        if(trial.kind==Kind::Boundary) {
            if(survives) trial={Kind::Route,keys.front()};
            else if(trial.delta<0) trial.delta=baseline.front().right+1;
            else return Verdict::Reject;
            return Verdict::More;
        }
        if(trial.kind==Kind::Route) {
            if(!survives) return original?Verdict::Invalid:Verdict::Reject;
            if(final) return Verdict::Pass;
        } else if(trial.kind==Kind::Shift) {
            auto& w=measured[row];
            if(survives) (side<0?w.left:w.right)=amount;
            if(!survives || amount==radius) {
                if(side>0) {
                    if(!original && (row==0 ? w.width()<goal : !w.preserves(baseline[row])))
                        return Verdict::Reject;
                    if(original && row==0 && w.width()>=goal) return Verdict::Already;
                    if(row>0) {
                        auto old=original?w:baseline[row];
                        for(int d=-old.left;d<=old.right;++d)
                            if(d) bypass.push_back({Kind::Bypass,keys.front(),d,keys[row]});
                    }
                    ++row;
                }
                side=-side;amount=1;
            } else ++amount;
        } else {
            if(original) {
                if(!skip && survives) return Verdict::Invalid;
                originalSkips.push_back(survives);
            } else if(survives && (size_t(skip)>=originalSkips.size() || !originalSkips[skip]))
                return Verdict::Reject;
            ++skip;
        }
        if(row<keys.size()) trial={Kind::Shift,keys[row],side*amount};
        else if(size_t(skip)<std::size(probes)) trial={probes[skip],keys.front()};
        else if(size_t(skip)<checks()) trial=bypass[skip-std::size(probes)];
        else {final=true;trial={Kind::Route,keys.front()};}
        return Verdict::More;
    }
};
}
