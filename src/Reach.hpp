#pragma once
#include "Contacts.hpp"
#include "Calibration.hpp"
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <queue>
#include <random>
#include <condition_variable>
#include <tuple>
#include <cstdint>

// All coordinates are copied on the game thread. A predictor state is only
// interchangeable inside one field; it is never a native GD checkpoint.
namespace afw::reach {
using route::Events;
struct Box {float left,right,bottom,top; bool solid,uncertain;};
struct Start {
    int tick=0,mode=0;
    float x=0,y=0,vx=0,vy=0,half=15;
    bool ground=false,inverted=false,dual=false;
    double gravity=0;
};
struct Field {
    Start start;
    std::vector<Box> boxes;
    int impact=0,lane=0;
    bool risky=false;
    Events prefix,partner,original;
    std::vector<Contact> cues;
    int bends=0;
    Fit fit;
};
enum Source {Beam, AStar, Monte, Continuous, ContactInput, Sources};
struct Proposal {Events events; double score; int source;};
struct Stats {
    int expanded=0,reused=0,reachable=0,viable=0,astar=0,rollouts=0,refined=0;
};
struct Result {std::vector<Proposal> options;Stats stats;};
constexpr int stride=3,steps=64,unit=64;
struct Point {
    int y=0,vy=0,edgeAge=24,pressAge=40;
    bool down=false,floor=false,up=false;
    auto operator<=>(Point const&) const=default;
};
struct Move {Point end;double cost=0;bool alive=true;};
struct Link {int next;bool flip;double price;};
struct Node {
    Point state;
    double price=0;
    std::uint64_t mask=0;
    std::vector<Link> arcs;
    double remaining=1e20;
};
struct Solver {
    Field const& f;
    std::atomic<bool> const& stop;
    std::mt19937 rng;
    Result out;
    std::array<std::vector<Box>,steps*stride+1> slices;
    std::map<std::tuple<int,Point,bool>,Move> transitions;
    Point root;
    Segment plan;
    bool platform=false;
    static constexpr int horizon=steps;
    static_assert(steps<=64);
    Solver(Field const& field,std::atomic<bool> const& cancel,unsigned seed):
        f(field),stop(cancel),rng(seed),plan(field.start.mode,field.start.dual,field.bends,field.cues) {
        auto const& s=f.start;
        root.down=f.prefix.size()%2;root.up=s.inverted;root.floor=s.ground;
        root.vy=int(std::round(s.vy*unit));
        if(!f.prefix.empty()){
            root.edgeAge=std::clamp(s.tick-f.prefix.back(),0,24);
            int i=int(f.prefix.size())-(root.down?1:2);
            root.pressAge=std::clamp(s.tick-f.prefix[i],0,40);
        }
        for(auto b:f.boxes) {
            // In configuration space the player's centre is a point.
            b.left-=s.half;b.right+=s.half;
            b.bottom-=s.half+s.y;b.top+=s.half-s.y;
            if(b.solid&&!b.uncertain&&s.x>=b.left&&s.x<=b.right&&
               std::abs(s.inverted?b.bottom:b.top)<.25f)platform=true;
            for(int t=1;t<=steps*stride;++t){
                double x=s.x+s.vx*t;
                if(x>=b.left && x<=b.right)slices[t].push_back(b);
            }
        }
    }
    bool legal(Point p,bool flip) const {
        return !flip || (p.edgeAge+1>=route::minEdge && (p.down || p.pressAge+1>=route::minPress));
    }
    // Lightweight discrete motion in local world coordinates. Obstacles
    // with uncertain transforms contribute cost but cannot block a cell.
    bool step(Point& p,int t,bool flip,double& cost) const {
        if(!legal(p,flip))return false;
        bool press=flip && !p.down;
        if(flip){
            cost+=.55+std::max(0,12-p.edgeAge)*.09;
            p.edgeAge=0;p.down=!p.down;
            if(press)p.pressAge=0;
        } else ++p.edgeAge;
        p.edgeAge=std::min(24,p.edgeAge);
        if(!press)p.pressAge=std::min(40,p.pressAge+1);
        auto mode=f.start.mode;
        if(press && ((mode==2 && p.floor)||mode==7||mode==6))p.up=!p.up;
        int sign=p.up?-1:1;
        int old=p.y;
        if(mode==4) p.vy=int(std::round(std::abs(f.start.vx)*unit*(f.start.half<11?2:1)))*sign*(p.down?1:-1);
        else if(mode==1)p.vy=std::clamp(p.vy+sign*(p.down?4:-4),-200,200);
        else {
            if((mode==3 && press)||((mode==0||mode==5)&&p.down&&p.floor))
                p.vy=sign*(mode==3?155:188);
            p.vy=std::clamp(p.vy-sign*(mode==5 && p.down && p.vy*sign>0?2:5),-270,270);
        }
        if((mode==4 || mode==1 || mode==0 || mode==3 || mode==5 || mode==7) &&
           !p.floor && !flip && !(mode==5 && p.down)){
            int limit=mode==4?1500:mode==1?200:270;
            p.vy=std::clamp(p.vy+sign*int(std::round(f.fit.delta[p.down])),-limit,limit);
        }
        p.y+=p.vy;p.floor=false;
        if(f.start.ground && !platform && sign*p.y<=0 && p.up==f.start.inverted && mode!=4){
            p.y=p.vy=0;p.floor=true;
        }
        float clearance=48;
        for(auto const& b:slices[t]){
            float y=float(p.y)/unit;
            float gap=std::max(b.bottom-y,y-b.top);
            if(gap<=0 && b.solid && !b.uncertain && mode!=4 &&
               (p.up?float(old)/unit<=b.bottom+.02f:float(old)/unit>=b.top-.02f)){
                p.y=int(std::round((p.up?b.bottom:b.top)*unit));p.floor=true;p.vy=0;
                continue;
            }
            if(gap<0 && !b.uncertain)return false;
            if(b.uncertain){if(gap<3)cost+=.12;continue;}
            clearance=std::min(clearance,gap);
        }
        cost+=1.0/(3+clearance);
        return true;
    }
    Move advance(int k,Point p,bool flip) {
        auto key=std::make_tuple(k,p,flip);
        if(auto it=transitions.find(key);it!=transitions.end()){++out.stats.reused;return it->second;}
        Move m{p};
        for(int j=plan.knots[k];j<plan.knots[k+1];++j)if(!step(m.end,j,flip&&j==plan.knots[k],m.cost)){m.alive=false;break;}
        ++out.stats.expanded;
        if(transitions.size()<12000)transitions.emplace(key,m);
        return m;
    }
    Events edges(std::uint64_t mask,int n)const{
        Events e;
        for(int k=0;k<n;++k)if(mask&(std::uint64_t{1}<<k))e.push_back(f.start.tick+plan.knots[k]);
        return e;
    }
    double evaluate(Events const& e,int offset=0)const{
        Point p=root;size_t i=0;double cost=0;
        for(int j=1;j<=steps*stride;++j){
            int t=f.start.tick+j;
            if(i<e.size() && e[i]+offset<t)return 10000.;
            bool flip=i<e.size() && e[i]+offset==t;
            if(flip)++i;
            if(!step(p,j,flip,cost))return 100.+(steps*stride-j)*5.+cost;
        }
        return cost;
    }
    bool fits(Events const& tail)const{
        // Preserve edge parity and the longest rolling density check.
        auto n=f.prefix.size();
        auto skip=n>34?(n-34)&~size_t(1):0;
        Events e(f.prefix.begin()+skip,f.prefix.end());
        e.insert(e.end(),tail.begin(),tail.end());
        return route::humanSuffix(e,n-skip);
    }
    void offer(Events e,int src){
        if(e.empty() || e.front()>=f.impact || e.back()>f.start.tick+steps*stride)return;
        // Local event zero may actually be a release.
        if(!fits(e))return;
        for(auto& v:out.options)if(v.events==e)return;
        double value=evaluate(e);
        // A one-tick shift of the local rhythm estimates fragility. The
        // controller still tests every individual edge in the real game.
        value+=.12*(std::min(200.,evaluate(e,-1))+std::min(200.,evaluate(e,1)));
        auto& opts=out.options;
        opts.push_back({std::move(e),value,src});
        std::stable_sort(opts.begin(),opts.end(),[](auto& a,auto& b){return a.score<b.score;});
        if(opts.size()>16)opts.pop_back();
    }
    // Do not require the approximation to simulate an orb or portal.
    // Try its actual input in native physics, keeping compatible later inputs.
    void contacts(){
        auto cues=f.cues;
        auto rank=[&](Contact c){
            int lag=f.impact-f.start.tick-c.enter;
            return (lag<0?500:lag)+int(std::min(c.distance,500.f)*.25f)+
                (c.kind==Cue::Orb || c.kind==Cue::Dash?0:32);
        };
        std::stable_sort(cues.begin(),cues.end(),[&](auto a,auto b){return rank(a)<rank(b);});
        int added=0;
        // Single edits may all die at the same obstacle if two activations
        // are required. Test a coordinated sequence alongside them.
        std::vector<int> rings;
        for(auto c:cues)if(c.kind==Cue::Orb && c.center+f.start.tick<=f.impact)
            rings.push_back(f.start.tick+c.center);
        std::sort(rings.begin(),rings.end());
        for(int shift:{0,-2,2}){
            Events seq;
            if(root.down && !rings.empty())seq.push_back(rings.front()+shift-route::minEdge);
            int count=0;
            for(int t:rings){
                if(count && t+shift-seq[seq.size()-2]<route::minPress)continue;
                seq.push_back(t+shift);seq.push_back(t+shift+10+count%3);
                if(++count==5)break;
            }
            if(count>=2 && seq.front()>f.start.tick && fits(seq)){
                out.options.push_back({std::move(seq),double(added)*6+1,ContactInput});
                ++added;
            }
        }
        for(int pass=0;pass<4 && !stop;++pass)for(auto c:cues){
            if(stop || added>=10)return;
            int at=c.center;
            if(c.kind==Cue::Hazard)at=c.enter-std::array{24,12,36,6}[pass];
            else if(c.kind==Cue::Ledge)at=c.leave-std::array{1,6,14,22}[pass];
            else at=std::array{c.center,c.enter,c.leave,c.enter-6}[pass];
            int t=f.start.tick+at;
            if(at<1 || t>f.impact)continue;
            Events e=f.prefix;
            bool tap=c.kind==Cue::Orb||c.kind==Cue::Dash||c.kind==Cue::Landing||
                ((c.kind==Cue::Ledge||c.kind==Cue::Hazard)&&(f.start.mode==0||f.start.mode==5));
            if(tap && e.size()%2){
                if(at<=route::minEdge)continue;
                e.push_back(t-route::minEdge);
            }
            e.push_back(t);
            if(tap)e.push_back(t+(c.kind==Cue::Dash?std::array{32,54,18,80}[pass]:10+pass*3));
            if(!route::humanSuffix(e,f.prefix.size()))continue;
            auto suffix=std::lower_bound(f.original.begin(),f.original.end(),e.back()+route::minEdge);
            if(suffix!=f.original.end() && (size_t(suffix-f.original.begin())%2)==e.size()%2){
                auto len=e.size();
                e.insert(e.end(),suffix,f.original.end());
                if(!route::humanSuffix(e,len))e.resize(len);
            }
            if(e==f.original)continue;
            e.erase(e.begin(),e.begin()+f.prefix.size());
            if(std::any_of(out.options.begin(),out.options.end(),[&](auto& v){return v.events==e;}))continue;
            out.options.push_back({std::move(e),double(added)*4+3,ContactInput});
            ++added;
        }
    }
    void graph(){
        std::array<std::vector<Node>,steps+1> layers;
        layers[0].push_back({root});
        int depth=0;
        for(int k=0;k<horizon && !stop;++k) {
            auto& cur=layers[k];auto& next=layers[k+1];
            std::map<Point,int> byState;
            for(auto& node:cur)for(bool flip:{false,true}){
                auto m=advance(k,node.state,flip);
                if(!m.alive)continue;
                double g=node.price+m.cost;
                auto mask=node.mask|(std::uint64_t(flip)<<k);
                auto [it,fresh]=byState.emplace(m.end,int(next.size()));
                if(fresh)next.push_back({m.end,g,mask});
                else if(auto& best=next[it->second];g<best.price){best.price=g;best.mask=mask;}
                node.arcs.push_back({it->second,flip,m.cost});
            }
            if(next.empty())break;
            depth=k+1;
            // Bound the beam while reserving different altitude/velocity bands.
            std::vector<int> rank(next.size());
            std::iota(rank.begin(),rank.end(),0);
            std::stable_sort(rank.begin(),rank.end(),[&](int i,int j){return next[i].price<next[j].price;});
            std::set<std::tuple<int,int,bool>> seen;
            std::vector<Node> keep;std::vector<int> index(next.size(),-1);
            for(int pass:{0,1})for(int i:rank){
                if(int(keep.size())>=plan.width)break;
                auto p=next[i].state;
                if(index[i]>=0 || (!pass&&!seen.emplace(p.y/(unit*plan.band),p.vy/48,p.up).second))continue;
                index[i]=int(keep.size());keep.push_back(std::move(next[i]));
            }
            for(auto& node:cur){
                for(auto& l:node.arcs)l.next=index[l.next];
                std::erase_if(node.arcs,[](Link const& l){return l.next<0;});
            }
            next.swap(keep);out.stats.reachable+=int(next.size());
        }
        if(!depth||stop)return;
        for(auto& node:layers[depth])node.remaining=0;
        // Reverse Frame Gaps: propagate viable continuations and exact
        // cheapest remaining costs inside the sampled graph only.
        for(int k=depth-1;k>=0;--k)for(auto& node:layers[k]){
            for(auto a:node.arcs)node.remaining=std::min(node.remaining,a.price+layers[k+1][a.next].remaining);
            if(node.remaining<1e19)++out.stats.viable;
        }
        using Entry=std::tuple<double,int,int,double,std::uint64_t>;
        std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> open;
        open.emplace(layers[0][0].remaining,0,0,0.,0u);
        while(!open.empty()&&out.stats.astar<800 && out.options.size()<6 && !stop){
            auto [score,neg,i,g,mask]=open.top();open.pop();++out.stats.astar;
            int k=-neg;
            if(k==depth){offer(edges(mask,k),AStar);continue;}
            for(auto a:layers[k][i].arcs){
                auto h=layers[k+1][a.next].remaining;
                if(h<1e19)open.emplace(g+a.price+h,-k-1,a.next,g+a.price,mask|(std::uint64_t(a.flip)<<k));
            }
        }
        for(auto& node:layers[depth])if(!stop)offer(edges(node.mask,depth),Beam);
    }
    void monte(){
        struct Tree {int child[2]{-1,-1},visits=0;double reward=0;};
        std::vector<Tree> tree(1);
        for(int n=0;n<256 && !stop;++n){
            Point p=root;double price=0;std::uint64_t mask=0;
            int i=0,k=0;std::vector<int> path{0};bool rollout=false;
            for(;k<horizon;++k){
                bool flip=false;
                if(legal(p,true)){
                    if(rollout)flip=(rng()%(plan.focus[k]?2:plan.divisor))==0;
                    else {
                        auto ucb=[&](int c){
                            if(c<0)return 1e9;
                            auto& v=tree[c];
                            return v.reward/v.visits+1.25*std::sqrt(std::log(tree[i].visits+1.)/v.visits);
                        };
                        flip=ucb(tree[i].child[1])>ucb(tree[i].child[0]);
                    }
                }
                if(!rollout){
                    int j=tree[i].child[flip];
                    if(j<0){j=int(tree.size());tree[i].child[flip]=j;tree.emplace_back();rollout=true;}
                    i=j;path.push_back(i);
                }
                auto m=advance(k,p,flip);
                mask|=std::uint64_t(flip)<<k;price+=m.cost;
                if(!m.alive)break;
                p=m.end;
            }
            double reward=double(k)/horizon-.003*price;
            for(int j:path){++tree[j].visits;tree[j].reward+=reward;}
            ++out.stats.rollouts;
            if(plan.knots[k]-1+f.start.tick>=f.impact-12)offer(edges(mask,std::min(k+1,horizon)),Monte);
        }
    }
    // Shifting the entire rhythm can hide a single fragile release.
    // Penalize individual perturbations, never forbid a native attempt.
    void margins(){
        for(auto& option:out.options){
            if(stop || option.score>=90.)break;
            auto e=option.events;
            int failed=0;
            for(auto& tick:e){
                if(stop) return;
                int base=tick;
                for(int sign:{-1,1}){
                    tick=base+sign;
                    if(evaluate(e)>=100.)++failed;
                }
                tick=base;
            }
            option.score+=std::min(18.,failed*2.);
        }
        std::stable_sort(out.options.begin(),out.options.end(),[](auto& a,auto& b){return a.score<b.score;});
    }
    void refine(){
        if(out.options.empty())return;
        // Cross entropy over real-valued input times, quantized only at rollout.
        auto seed=out.options.front().events;
        std::vector<double> mean(seed.begin(),seed.end()),sd(seed.size(),4.);
        std::normal_distribution<double> normal;
        for(int n=0;n<5 && !stop;++n){
            std::vector<std::pair<double,Events>> pop;
            for(int sample=0;sample<32;++sample){
                Events e=seed;
                for(size_t j=0;j<e.size();++j)e[j]=int(std::lround(mean[j]+sd[j]*normal(rng)));
                if(e.front()<=f.start.tick||e.back()>f.start.tick+steps*stride)continue;
                if(!fits(e))continue;
                pop.emplace_back(evaluate(e),std::move(e));++out.stats.refined;
            }
            std::sort(pop.begin(),pop.end());
            int count=std::min(6,int(pop.size()));if(!count)break;
            for(int i=0;i<count;++i)offer(pop[i].second,Continuous);
            for(size_t j=0;j<mean.size();++j){
                double avg=0,var=0;
                for(int i=0;i<count;++i)avg+=pop[i].second[j]/double(count);
                for(int i=0;i<count;++i)var+=std::pow(pop[i].second[j]-avg,2)/count;
                mean[j]=avg;sd[j]=std::max(.7,std::sqrt(var));
            }
        }
    }
};
}

namespace afw::reach {
struct Batch {
    Field field;
    std::atomic<bool> cancel=false;
    Result answers[2];
    std::atomic<int> done=0;
};
// A single outstanding window. Workers own numeric copies only, never an
// engine or session pointer. Closing a level drops results without a join.
class Pool {
    std::mutex gate;
    std::condition_variable cv;
    std::shared_ptr<Batch> latest;
    std::jthread workers[2];
    void loop(std::stop_token token,int index) {
        std::weak_ptr<Batch> previous;
        for(;;) {
            std::shared_ptr<Batch> b;
            {
                std::unique_lock lock(gate);
                cv.wait(lock,[&]{return token.stop_requested() || (latest && previous.lock()!=latest);});
                if(token.stop_requested())return;
                b=latest;previous=b;
            }
            try {
                if(!b->cancel) {
                    Solver solver(b->field,b->cancel,unsigned(b->field.impact*13+index));
                    if(index)solver.monte();else solver.graph();
                    solver.refine();solver.margins();
                    if(!index&&!b->cancel)solver.contacts();
                    b->answers[index]=std::move(solver.out);
                }
            } catch(...) { b->answers[index]={}; }
            ++b->done;
        }
    }
public:
    Pool() {
        try {
            for(int i=0;i<2;++i)workers[i]=std::jthread([this,i](std::stop_token t){loop(t,i);});
        }catch(...){shutdown();throw;}
    }
    void shutdown(){
        {std::lock_guard lock(gate);if(latest)latest->cancel=true;
         for(auto& w:workers)w.request_stop();}
        cv.notify_all();
    }
    ~Pool(){shutdown();}
    void submit(std::shared_ptr<Batch> b){
        {std::lock_guard lock(gate);if(latest)latest->cancel=true;latest=std::move(b);}
        cv.notify_all();
    }
};
inline Pool& pool(){static Pool instance;return instance;}

// Conflicts are valid only with identical control prefixes through the
// observed death, including the partner. Never generalize from spatial bins.
struct Conflict {
    Events lane,other;
    int tick;
    bool matches(Events const& a,Events const& b)const {
        auto fits=[this](Events const& e,Events const& prev){
            return std::equal(e.begin(),std::upper_bound(e.begin(),e.end(),tick),prev.begin(),prev.end());
        };
        return fits(a,lane)&&fits(b,other);
    }
};
struct Portfolio {
    struct Sample {Start s;bool valid=false;int generation=-1;};
    std::array<Sample,193> past[2]{};
    std::shared_ptr<Batch> work;
    struct Bid {Events inputs;int source;};
    std::deque<Bid> ready;
    std::deque<Conflict> conflicts[2];
    int scans=0,at=0,trial=0,wins[Sources]{},uses[Sources]{},arm=-1;
    int requests=0,blocked=0;
    void resetSamples(){++trial;}
    void cancel(){if(work)work->cancel=true;}
    void record(int lane,Start s) {
        if(s.tick<0 || !std::isfinite(s.x)||!std::isfinite(s.y)||std::abs(s.x)>1.e7f||std::abs(s.y)>1.e7f)return;
        auto& buf=past[lane];
        auto& dst=buf[s.tick%193];
        dst={s,false,trial};
        if(s.tick<1)return;
        auto& p=buf[(s.tick-1)%193];
        if(p.generation!=trial || p.s.tick!=s.tick-1 || p.s.mode!=s.mode || p.s.inverted!=s.inverted || p.s.gravity!=s.gravity || p.s.dual!=s.dual || p.s.half!=s.half)return;
        dst.s.vx=s.x-p.s.x;dst.s.vy=s.y-p.s.y;
        dst.valid=std::abs(dst.s.vx)>.05f && std::abs(dst.s.vx)<8.f && std::abs(dst.s.vy)<12.f;
    }
    // A cut must not propagate a pre-portal velocity into the next room.
    // Alternate the late approach with an earlier entrance on retries.
    int approach(int lane,int impact,int& bends)const{
        auto const& buf=past[lane];
        int first=std::max(1,impact-156),last=0,landing=0,mode=0;
        float vx=0,vy=0;
        for(int t=impact-1;t>=first;--t){
            auto const& v=buf[t%193];
            if(v.generation!=trial || !v.valid || v.s.tick!=t){
                if(last)break;
                continue;
            }
            if(last && (std::abs(v.s.vx-vx)>.12f*std::abs(vx)+.02f))break;
            if(last && vy*v.s.vy<0)++bends;
            if(!landing && last && !v.s.ground && buf[(t+1)%193].s.ground)landing=t+1;
            last=t;mode=v.s.mode;vx=v.s.vx;vy=v.s.vy;
        }
        if(!last || impact-last<10 || requests%3==2)return first;
        int span=bends>=3?72:mode==4?108:(mode==1||mode==7)?144:120;
        if(requests%3==1)span=std::max(48,span/2);
        if(landing && impact-landing>=18 && requests%3==0)last=landing;
        return std::max(last,impact-span);
    }
    void calibrate(Field& f,int lane,Events const& inputs)const{
        auto const& s=f.start;
        if(s.mode==2 || s.mode==6 || s.tick<1)return;
        auto const& buf=past[lane];
        Residuals errors[2];
        auto edge=std::upper_bound(inputs.begin(),inputs.end(),s.tick);
        int sign=s.inverted?-1:1;
        for(int j=1;j<=192 && j+s.tick<f.impact;++j){
            int t=s.tick+j;
            auto const& sample=buf[t%193];
            auto const& a=buf[(t-1)%193].s;
            auto const& b=sample.s;
            if(sample.generation!=trial || !sample.valid || b.tick!=t ||
               b.mode!=s.mode || b.inverted!=s.inverted || b.half!=s.half ||
               b.gravity!=s.gravity || b.dual!=s.dual ||
               std::abs(b.vx-s.vx)>.02f+.08f*std::abs(s.vx))break;
            bool changed=edge!=inputs.end() && *edge<=t;
            while(edge!=inputs.end() && *edge<=t)++edge;
            bool down=(edge-inputs.begin())%2;
            if(changed || a.ground || b.ground || (s.mode==5 && down))continue;
            float err=0;
            if(s.mode==4){
                float nominal=std::abs(s.vx)*(s.half<11?2:1)*(down?1:-1);
                if(sign*b.vy*nominal<=0)continue;
                err=(b.vy*sign-nominal)*unit;
            }else{
                float cap=s.mode==1?200:270;
                if(std::max(std::abs(a.vy),std::abs(b.vy))*unit>=cap-6)continue;
                float nominal=s.mode==1?(down?4.f:-4.f):-5.f;
                err=(b.vy-a.vy)*unit*sign-nominal;
                if(std::abs(err)>10)continue;
            }
            errors[down].add(err);
        }
        for(int i=0;i<2;++i)f.fit.delta[i]=errors[i].correction(s.mode==4?
            std::abs(s.vx)*unit*.35f:3.f);
    }
    void learn(Events const& a,Events const& b,int lane,int tick) {
        if(tick<1)return;
        auto cut=[tick](Events const& e){return Events(e.begin(),std::upper_bound(e.begin(),e.end(),tick));};
        auto& bad=conflicts[lane];
        if(bad.size()>=20)bad.pop_front();
        bad.push_back({cut(a),cut(b),tick});
    }
    void start(Field f){
        cancel();ready.clear();
        work=std::make_shared<Batch>();
        work->field=std::move(f);
        at=work->field.impact;++requests;
        try { pool().submit(work); } catch(...) {work.reset();}
    }
    void collect(){
        if(!work||work->cancel||work->done!=2||scans==requests)return;
        scans=requests;
        auto& f=work->field;
        std::array<std::vector<Proposal>,Sources> groups;
        for(auto& a:work->answers)for(auto& option:a.options)
            groups[option.source].push_back(std::move(option));
        for(auto& g:groups)std::stable_sort(g.begin(),g.end(),[](auto& a,auto& b){return a.score>b.score;});
        for(int i=0;i<16;++i){
            int best=-1;double price=1.e20;
            for(int j=0;j<Sources;++j)if(!groups[j].empty()){
                double rank=groups[j].back().score-5.*(1+wins[j])/(1+uses[j]);
                if(rank<price){best=j;price=rank;}
            }
            if(best<0)break;
            if((price>=90. && !ready.empty()) || (f.risky && ready.size()>=3)) break;
            auto e=f.prefix;
            auto& tail=groups[best].back().events;
            e.insert(e.end(),tail.begin(),tail.end());
            groups[best].pop_back();
            if(route::human(e)&&std::none_of(ready.begin(),ready.end(),[&](auto& v){return e==v.inputs;}))
                ready.push_back({std::move(e),best});
        }
    }
    bool propose(route::Planner& p,Events const& partner,int lane){
        collect();
        if(!work||work->cancel||lane!=work->field.lane||partner!=work->field.partner||p.furthest>at+48)return false;
        while(!ready.empty()){
            auto b=std::move(ready.front());ready.pop_front();
            auto& bad=conflicts[lane];
            if(std::any_of(bad.begin(),bad.end(),[&](auto& c){return c.matches(b.inputs,partner);})){++blocked;continue;}
            if(!p.accept(std::move(b.inputs)))continue;
            arm=b.source;++uses[arm];p.edit=-1;
            return true;
        }
        return false;
    }
};
}
