#pragma once
#include "Coach.hpp"
#include <array>
#include <bit>
#include <random>
#include <atomic>
#include <memory>
#include <mutex>

namespace afw::skill {
constexpr int variants=2048;
constexpr int bounds[]={0,20,35,50,80,100};
struct Edge {
    double time;
    int lane,mode,section;
    bool down,valid;
    Data data;
    double end=0;
    bool shared=false;
};
struct Group {
    int total=0,ready=0,hits=0;
    Habit habit;
    bool enough() const {return total>0 && ready==total;}
};
struct Report {
    Group all;
    std::array<Group,5> sections;
    std::array<Group,8> modes;
    std::vector<Group> clicks;
    bool complete=false;
    Id hash=0;
};
inline Id fingerprint(std::vector<Edge> const& edges,bool complete) {
    Id h=1469598103934665603ULL;
    auto mix=[&](Id n){h=(h^n)*1099511628211ULL;};
    mix(complete);
    for(auto const& e:edges) {
        mix(std::bit_cast<Id>(e.time));mix(e.lane);mix(e.mode);mix(e.section);mix(e.down);mix(e.valid);mix(e.shared);mix(std::bit_cast<Id>(e.end));
        for(auto const& a:e.data.samples){mix(a.attempt);mix(std::bit_cast<Id>(a.delta));mix(a.missed);mix(a.death);}
        mix(e.data.samples.size());mix(std::bit_cast<Id>(e.data.nextTime));
        auto mask=[&](Mask const& m){
            mix(std::bit_cast<Id>(m.previous));mix(m.div);mix(m.ok.size());for(auto x:m.ok)mix(x);
        };
        mask(e.data.main);mix(e.data.following.size());for(auto& m:e.data.following)mask(m);
    }
    return h;
}
inline bool ready(Edge const& e) {
    return e.valid && !e.data.main.ok.empty() && e.data.samples.size()>=minimum &&
        std::count_if(e.data.samples.begin(),e.data.samples.end(),[](auto& x){return !x.missed;})>=5;
}
// Shared timing model for the full report and short DNA candidates.
struct Cursor {
    double last=-1.e9,offset=0;
    Data const* press=nullptr;
    bool accept(Data const& data,double time,bool down,Error const& sample,double shift=0) {
        double delta=sample.delta+shift;
        auto mask=&data.main;
        if(down && press && press->nextTime==time) {
            double nearest=1.e9;
            for(auto& branch:press->following) {
                double distance=std::abs(branch.previous-offset);
                if(distance<nearest){nearest=distance;mask=&branch;}
            }
        }
        bool hit=!sample.missed && time+delta>last && mask->hit(delta);
        if(!sample.missed)last=std::max(last,time+delta);
        if(down){press=hit?&data:nullptr;offset=delta;}
        return hit;
    }
};
// Keep each observed run intact until the next observation is unavailable.
inline std::shared_ptr<Report> simulate(std::vector<Edge> const& edges,bool complete,
                                       std::atomic<bool> const& cancel) {
    if(cancel.load())return {};
    auto hash=fingerprint(edges,complete);
    static std::mutex lock;
    static std::shared_ptr<Report> cached;
    {std::lock_guard guard(lock);if(cached && cached->hash==hash)return cached;}
    auto r=std::make_shared<Report>();
    r->complete=complete;r->hash=hash;r->clicks.resize(edges.size());
    std::mt19937 rng(0xAD014300u);
    struct Particle {
        int sample=-1;
        Cursor lanes[6];
        bool passed=true;
        unsigned failedSections=0,failedModes=0;
    };
    std::vector<Particle> trials(variants);

    Edge const* prevEdge=nullptr;
    for(std::size_t i=0;i<edges.size();++i) {
        if(cancel.load())return {};
        auto& e=edges[i];
        if(e.mode<0 || e.mode>7 || e.section<0 || e.section>=5 || e.lane<0 || e.lane>=6)return {};
        auto& row=r->clicks[i];auto& section=r->sections[e.section];auto& mode=r->modes[e.mode];
        auto& samples=e.data.samples;
        bool measured=ready(e);
        std::array<Group*,4> groups{&row,&section,&mode,&r->all};
        for(auto g:groups) {
            ++g->total;
            g->ready+=measured;
            for(auto& a:samples)if(!a.missed)g->habit.add(a.delta);
        }
        if(!measured) {
            for(auto& t:trials){t.sample=-1;t.lanes[e.lane]={};}
            prevEdge=&e;continue;
        }
        // Compute joins once per pair, not once per particle.
        std::array<int,48> next;
        next.fill(-1);
        std::array<std::array<int,4>,48> alternatives{};
        std::array<int,48> counts{};
        if(samples.size()>next.size())return {};
        if(prevEdge && ready(*prevEdge)) {
            int paired=0;
            std::size_t j=0,k=0;
            for(auto& a:prevEdge->data.samples) {
                while(j<samples.size() && samples[j].attempt<a.attempt)++j;
                if(j<samples.size() && samples[j].attempt==a.attempt) {
                    next[k]=int(j);++paired;
                }
                ++k;
            }
            // For a missing continuation, prefer attempts with a similar
            // preceding error. All alternatives must have a real pairing.
            auto& prior=prevEdge->data.samples;
            if(paired>=4)for(std::size_t a=0;a<prior.size();++a) {
                if(next[a]>=0)continue;
                std::array<std::pair<double,int>,48> candidates{};
                int n=0;
                for(std::size_t b=0;b<prior.size();++b)
                    if(next[b]>=0 && prior[a].missed==prior[b].missed)
                        candidates[n++]={std::abs(prior[a].delta-prior[b].delta),next[b]};
                counts[a]=std::min(n,4);
                std::partial_sort(candidates.begin(),candidates.begin()+counts[a],candidates.begin()+n);
                for(int l=0;l<counts[a];++l)alternatives[a][l]=candidates[l].second;
            }
            if(paired<4) {
                r->complete=false;
                if(prevEdge->section==e.section)section.ready--;
                if(prevEdge->mode==e.mode)mode.ready--;
            }
        }
        for(auto& t:trials) {
            int j=t.sample<0?-1:next[t.sample];
            if(j<0 && t.sample>=0 && counts[t.sample])
                j=alternatives[t.sample][rng()%counts[t.sample]];
            if(j<0)j=int(rng()%samples.size());
            t.sample=j;
            auto& sample=samples[j];
            bool hit=t.lanes[e.lane].accept(e.data,e.time,e.down,sample);
            if(sample.death>=0) {
                t.passed=false;
                if(e.end>0) {
                    int sectionIndex=0;
                    while(sectionIndex<4 && 100.*sample.death/e.end>=bounds[sectionIndex+1])++sectionIndex;
                    t.failedSections|=1u<<sectionIndex;
                }
            }
            row.hits+=hit;
            if(!hit){t.passed=false;t.failedSections|=1u<<e.section;t.failedModes|=1u<<e.mode;}
        }

        prevEdge=&e;
    }
    for(auto& t:trials) {
        r->all.hits+=t.passed;
        for(int i=0;i<5;++i)r->sections[i].hits+=!(t.failedSections&(1u<<i));
        for(int i=0;i<8;++i)r->modes[i].hits+=!(t.failedModes&(1u<<i));
    }
    if(cancel.load())return {};
    {std::lock_guard guard(lock);cached=r;}
    return r;
}
// Compare shifted candidates on the same actual attempts. This is
// guidance only. A nearby input may belong to a different physical route.
struct Target { double at; Data const* data; double time=-1; bool down=true; };
inline double matchedScore(std::vector<Target> const& targets) {
    if(targets.empty() || targets.size()>8)return 0;
    for(auto& target:targets) {
        auto& samples=target.data->samples;
        if(target.data->main.ok.empty() || samples.size()<minimum || std::count_if(samples.begin(),samples.end(),
            [](auto& a){return !a.missed;})<5)return 0;
    }
    int observed=0,survived=0;
    for(auto const& first:targets.front().data->samples) {
        Cursor cursor;
        bool known=true,ok=true;
        for(auto const& t:targets) {
            auto& v=t.data->samples;
            auto it=std::lower_bound(v.begin(),v.end(),first.attempt,
                [](auto const& a,Id id){return a.attempt<id;});
            if(it==v.end() || it->attempt!=first.attempt) {known=false;break;}
            double time=t.time<0?cursor.last+100.:t.time;
            ok=ok && cursor.accept(*t.data,time,t.down,*it,t.at) && it->death<0;
        }
        if(known){++observed;survived+=ok;}
    }
    return observed>=minimum?double(survived)/observed-.5:0.;
}
// Empirical tolerance for proposed rhythms, not a claim that a new
// route already has measured windows. Use paired per-attempt residuals.
struct Rhythm {
    std::array<std::vector<double>,8> changes;
    void add(int mode,Data const& a,Data const& b) {
        if(mode<0 || mode>=8 || a.samples.size()<minimum || b.samples.size()<minimum)return;
        auto& v=changes[mode];
        std::size_t j=0;
        for(auto& x:a.samples) {
            if(v.size()>=512)break;
            while(j<b.samples.size() && b.samples[j].attempt<x.attempt)++j;
            if(j<b.samples.size() && b.samples[j].attempt==x.attempt && !x.missed && !b.samples[j].missed)
                v.push_back(b.samples[j].delta-x.delta);
        }
    }
    double score(int mode,std::vector<int> const& e,int tick) const {
        if(mode<0 || mode>=8 || changes[mode].size()<minimum)return 0;
        auto& v=changes[mode];
        auto from=std::upper_bound(e.begin(),e.end(),tick);
        if(from==e.end())return 0;
        int gap=100000000;
        for(auto it=from;it!=e.end();++it)
            if(it!=e.begin())gap=std::min(gap,*it-it[-1]);
        int pass=0;
        for(auto delta:v)pass+=gap+delta>=6;
        return 4.*(double(pass)/v.size()-1.);
    }
};
}
