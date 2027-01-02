#include "Session.hpp"
#include "Learning.hpp"
#include "RouteDNA.hpp"
#include "History.hpp"
#include "Probability.hpp"
#include "SkillLog.hpp"
#include <functional>
#include <Geode/binding/GameObject.hpp>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <mutex>
#include <memory>

using namespace geode::prelude;
namespace afw {
namespace {
using namespace dna;
namespace fs=std::filesystem;
// One ordered writer. Readers only see complete, immutable snapshots.
struct Store {
    std::atomic<std::shared_ptr<Bank const>> published{};
    std::atomic<bool> error=false,stopped=false;
    std::mutex lock;
    std::condition_variable_any wake;
    std::deque<std::vector<Pattern>> jobs;
    std::deque<std::function<void()>> io;
    fs::path dir;
    std::jthread writer;
    void start() {
        if(writer.joinable()) return;
        dir=saveDir()/"route-dna"/"v1";
        writer=std::jthread([this](std::stop_token stop){
            try {
                auto bank=std::make_shared<Bank>();
                std::error_code ec;
                fs::create_directories(dir,ec);
                if(ec) error=true;
                std::vector<fs::path> files;
                for(fs::directory_iterator it(dir,ec),end;!ec && it!=end && !stop.stop_requested();it.increment(ec))
                    if(it->path().extension()==".dna" && it->is_regular_file(ec) && it->file_size(ec)<=1048576)
                        files.push_back(it->path());
                std::sort(files.rbegin(),files.rend());
                for(auto const& f:files) {
                    if(stop.stop_requested() || bank->count>=32768) break;
                    // A malformed file or unconvertible Windows filename
                    // must not stop later profile reads on the shared worker.
                    try {
                        auto bytes=history::read(f);
                        auto name=std::to_string(gaps::nameKey(bytes));
                        if(!bytes.empty() && f.stem()==fs::path(name)) decode(*bank,bytes);
                        else error=true;
                    } catch(...) {error=true;}
                }
                published.store(bank);
                for(;;) {
                    std::unique_lock guard(lock);
                    wake.wait(guard,stop,[&]{return !jobs.empty() || !io.empty();});
                    if(!io.empty()) {
                        auto fn=std::move(io.front());io.pop_front();guard.unlock();
                        try {fn();} catch(...) {error=true;}
                        continue;
                    }
                    if(jobs.empty()) break;
                    auto batch=std::move(jobs.front());jobs.pop_front();guard.unlock();
                    try {
                        auto bytes=encode(batch);
                        auto file=dir/(std::to_string(gaps::nameKey(bytes))+".dna");
                        if(!history::publish(file,bytes) && history::read(file)!=bytes) error=true;
                        auto next=std::make_shared<Bank>(*bank);
                        for(auto& p:batch) next->add(std::move(p));
                        bank=std::move(next);published.store(bank);
                    } catch(...) {error=true;}
                }
            } catch(...) {error=true;}
            stopped=true;
        });
    }
    bool enqueue(std::function<void()> fn) {
        std::lock_guard guard(lock);
        if(stopped || io.size()>=64){error=true;return false;}
        io.push_back(std::move(fn));wake.notify_one();return true;
    }
    void submit(std::vector<Pattern> data) {
        if(data.empty())return;
        std::lock_guard guard(lock);
        if(stopped || jobs.size()>=8) {error=true;return;}
        jobs.push_back(std::move(data));wake.notify_one();
    }
};
Store& storage(){static Store s;return s;}
struct ReadTask {
    std::atomic<bool> done=false;
    skill::Observations records;
    skill::Outcomes outcomes;
};
struct Index {
    PlayLayer* layer=nullptr;
    Id revision=1469598103934665603ULL;

    unsigned object=0,total=0;
    bool ready=false,risky=false;
    std::unordered_map<int,std::vector<unsigned>> bins;
    std::unordered_map<GameObject*,unsigned> slots;
    skill::Outcomes outcomes;
    std::vector<Context> trace,motifs;
    float prevX[2]{};
    bool partnerActive=false;
    int last=-2,offered[2]={-1,-1};
    // Exact per-search keys include the channel and up to eight event times.
    std::map<std::array<int,9>,double> scores;
    std::shared_ptr<Bank const> active;
    Id epoch=0;
    std::shared_ptr<ReadTask> load;
    std::size_t mergeAt=0;
} world;
int quant(double n,double scale) {
    return std::isfinite(n)?int(std::clamp(std::round(n*scale),-1.e8,1.e8)):0;
}
int mode(PlayerObject* p){
    return p->m_isShip?1:p->m_isBall?2:p->m_isBird?3:p->m_isDart?4:
        p->m_isRobot?5:p->m_isSpider?6:p->m_isSwing?7:0;
}
Id geometry(PlayLayer* pl,PlayerObject* p,bool& risky,Id* motif=nullptr,int vx=0) {
    float x=p->getPositionX(),y=p->getPositionY();
    if(!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>1.e7f)return 0;
    int cell=int(std::floor(x/96));
    std::array<Id,64> local{},fine{},relative{};
    auto layer=pl->m_objectLayer;
    if(layer)risky|=layer->getRotationX()!=0 || layer->getRotationY()!=0 ||
        layer->getScaleX()!=1 || layer->getScaleY()!=1;
    int used=0,checked=0;
    for(int j=cell-2;j<=cell+2;++j) {
        auto bin=world.bins.find(j);
        if(bin==world.bins.end())continue;
        for(auto i:bin->second) {
            if(++checked>128)return 0;
            auto o=static_cast<GameObject*>(pl->m_objects->objectAtIndex(i));
            if(!o) return 0;
            float dx=o->getPositionX()-x,dy=o->getPositionY()-y;
            if(std::abs(dx)>180 || std::abs(dy)>120)continue;
            if(used>=64)return 0;
            auto box=o->getObjectRect();
            auto rx=quant(o->getRotationX(),10),ry=quant(o->getRotationY(),10);
            risky|=rx || ry || o->m_isTrigger || o->m_groupCount || o->m_isNoTouch ||
                   std::abs(o->getScaleX())!=1 || std::abs(o->getScaleY())!=1;
            Id key=o->m_objectID;
            for(int v:{quant(dx,.1),quant(dy,.1),rx,ry,quant(box.size.width,10),quant(box.size.height,10),
                       quant(box.origin.x-o->getPositionX(),10),quant(box.origin.y-o->getPositionY(),10),
                       quant(o->getScaleX(),100),quant(o->getScaleY(),100),int(o->isFlipX()),int(o->isFlipY()),int(o->m_isNoTouch)})
                key=mix(key,v);
            // Secondary vocabulary: time to contact and vertical offset.
            // Match repeated static corridors even under a modest speed change.
            if(motif && vx && !risky) {
                Id part=mix(1469598103934665603ULL,o->m_objectID);
                for(int v:{quant(dx,25./vx),quant(dy,.2),quant(box.size.width,10),quant(box.size.height,10),
                    quant(box.origin.x-o->getPositionX(),10),quant(box.origin.y-o->getPositionY(),10),
                    int(o->isFlipX()),int(o->isFlipY())})part=mix(part,v);
                relative[used]=part;
            }
            fine[used]=mix(mix(key,quant(dx,100)),quant(dy,100));
            local[used++]=key;
        }
    }
    if(!used)return 0;
    if(motif && vx && !risky){
        std::sort(relative.begin(),relative.begin()+used);
        *motif=mix(0x4146574d4f544946ULL,used);
        for(int i=0;i<used;++i)*motif=mix(*motif,relative[i]);
    }
    if(risky)local=fine;
    std::sort(local.begin(),local.begin()+used);
    Id hash=used;
    if(risky && pl->m_objectLayer) {
        hash=mix(hash,quant(layer->getRotationX(),100));
        hash=mix(hash,quant(layer->getRotationY(),100));
        hash=mix(hash,quant(layer->getPositionX(),100));
        hash=mix(hash,quant(layer->getPositionY(),100));
        hash=mix(hash,quant(layer->getScaleX(),100));
        hash=mix(hash,quant(layer->getScaleY(),100));
    }
    for(int j=0;j<used;++j)hash=mix(hash,local[j]);
    return hash;
}
}
void learningOpen(PlayLayer* pl) {
    world={};world.layer=pl;
    if(!pl || !pl->m_level || !pl->m_objects)return;
    world.total=pl->m_objects->count();

    try {storage().start();}
    catch(...) {storage().error=true;}
}
static fs::path profilePath(){
    auto& s=state();
    return saveDir()/"skills"/"v1"/(std::to_string(s.skillRevision)+"-"+
        std::to_string(gaps::identity(s.analyzed))+".skill");
}
skill::Impact captureImpact(PlayLayer* pl,GameObject* object,int player,double percent) {
    skill::Impact hit;
    hit.player=player;
    if(percent>=0 && percent<=100)hit.percent=percent;
    if(!object || !pl || pl!=world.layer || !pl->m_objects)return hit;
    auto it=world.slots.find(object);
    if(it==world.slots.end() || it->second>=pl->m_objects->count() ||
       pl->m_objects->objectAtIndex(it->second)!=object)return hit;
    auto box=object->getObjectRect();
    auto indexed=hit;
    indexed.slot=int(it->second);indexed.type=object->m_objectID;
    indexed.x=box.origin.x;indexed.y=box.origin.y;
    indexed.w=box.size.width;indexed.h=box.size.height;
    indexed.died=true;
    return indexed.geometryValid()?indexed:hit;
}
static std::uint64_t generation=0;
std::uint64_t profileGeneration(){return generation;}
skill::Outcomes recentAttempts(){return world.outcomes;}
void logAttempt(skill::Impact hit) {
    auto id=hit.attempt;
    auto& s=state();
    if(storage().stopped || !storage().writer.joinable() || s.analyzed.inputs.empty())return;
    if(world.epoch==s.skillEpoch)world.outcomes.add(hit);
    ++generation;
    std::vector<skill::Entry> events;
    for(auto& r:s.results) {
        auto& v=r.personal.samples;
        if(!v.empty() && v.back().attempt==id)events.push_back({skill::key(r),v.back()});
    }
    storage().enqueue([hit,entries=std::move(events),path=profilePath()]{
        if(!skill::append(path,entries,hit))storage().error=true;
    });
}
static void readProfile(){
    auto& s=state();
    if(storage().stopped) {
        if(world.load || world.epoch!=s.skillEpoch) {
            world.load.reset();world.outcomes={};world.epoch=s.skillEpoch;++generation;
        }
        return;
    }
    if(busy() || s.temporary || s.analyzed.inputs.empty() || !storage().writer.joinable())return;
    if(world.epoch!=s.skillEpoch) {
        // Never expose another macro's outcomes, even if the I/O queue
        // is currently full and this request must be retried.
        world.outcomes={};world.load.reset();
        auto task=std::make_shared<ReadTask>();
        if(!storage().enqueue([task,path=profilePath()]{
            try {task->records=skill::readLog(path,&task->outcomes);}
            catch(...) {storage().error=true;}
            task->done=true;
        }))return;
        ++generation;
        world.load=std::move(task);
        world.epoch=s.skillEpoch;world.mergeAt=0;
    }
    if(!world.load || !world.load->done)return;
    auto end=std::min(s.results.size(),world.mergeAt+128);
    while(world.mergeAt<end) {
        auto& row=s.results[world.mergeAt++];
        auto it=world.load->records.find(skill::key(row));
        if(it!=world.load->records.end() && !row.stale)skill::merge(row.personal,it->second);
    }
    if(world.mergeAt>=s.results.size()) {
        for(auto& hit:world.load->outcomes.recent)world.outcomes.add(hit);
        world.outcomes.older=std::move(world.load->outcomes.older);
        world.outcomes.legacy=world.load->outcomes.legacy;
        world.load.reset();++generation;
    }
}
// The level may be paused while the report is open. Drain at most
// one slice from the completed background read on each UI update.
bool learningProfileReady() {
    readProfile();
    return !world.load && (world.epoch==state().skillEpoch ||
        state().analyzed.inputs.empty() || !storage().writer.joinable());
}
void learningIndex(PlayLayer* pl) {
    if(pl && world.layer==pl)readProfile();
    if(world.layer!=pl || !pl || !pl->m_objects || !pl->m_level)return;
    if(world.total!=pl->m_objects->count() || world.revision!=state().skillRevision) {
        world.ready=world.risky=false;
        world.object=0;world.total=pl->m_objects->count();
        world.slots.clear();world.bins.clear();world.trace.clear();world.motifs.clear();world.scores.clear();
        world.last=-2;world.offered[0]=world.offered[1]=-1;
    }
    if(world.ready)return;
    world.revision=state().skillRevision;

    unsigned limit=std::min(world.object+1024u,world.total);
    while(world.object<limit) {
        auto i=world.object++;
        auto o=static_cast<GameObject*>(pl->m_objects->objectAtIndex(i));
        if(!o)continue;
        world.slots.emplace(o,i);
        int id=o->m_objectID;
        if(id==901 || id==1268 || id==1346 || id==1347 || id==1616 ||
           (id>=1912 && o->m_isTrigger) || o->m_isSpawnOrderTrigger)world.risky=true;
        if(o->m_objectType==GameObjectType::Decoration)continue;
        auto x=o->getPositionX();
        if(std::isfinite(x) && std::abs(x)<1.e7f)world.bins[int(std::floor(x/96))].push_back(i);
    }
    world.ready=world.object==world.total && world.total && world.revision!=0;
}
// Use the existing incremental object index. Read live bounds on the
// main thread, then hand only rectangles to the numerical solvers.
bool reachGeometry(PlayLayer* pl,reach::Field& f) {
    if(!world.ready||world.layer!=pl||!pl||!pl->m_objects||
       world.total!=pl->m_objects->count()||world.revision!=state().skillRevision)return false;
    auto const& s=f.start;
    if(!std::isfinite(s.x)||!std::isfinite(s.y)||!std::isfinite(s.vx)||
       std::abs(s.x)>1.e7f || std::abs(s.vx)>8.f)return false;
    float end=s.x+s.vx*reach::steps*reach::stride;
    int lo=int(std::floor(std::min(s.x,end)/96))-1;
    int hi=int(std::floor(std::max(s.x,end)/96))+1;
    f.risky|=world.risky||pl->m_gameState.m_isDualMode;
    if(auto camera=pl->m_objectLayer)
        f.risky|=camera->getRotationX()!=0||camera->getRotationY()!=0||
            camera->getScaleX()!=1||camera->getScaleY()!=1;
    int checked=0;
    for(int j=lo;j<=hi;++j){
        auto bin=world.bins.find(j);
        if(bin==world.bins.end())continue;
        for(auto id:bin->second){
            if(++checked>512||f.boxes.size()>=128){f.risky=true;return !f.boxes.empty()||!f.cues.empty();}
            auto o=static_cast<GameObject*>(pl->m_objects->objectAtIndex(id));
            if(!o||o->m_isNoTouch||o->m_isTrigger)continue;
            auto solid=[]<class T>(T type){
                if constexpr(requires{T::Solid;})return type==T::Solid;
                return false;
            }(o->m_objectType);
            bool hazard=o->m_objectType==GameObjectType::Hazard;
            auto kind=solid?reach::Cue::Ledge:hazard?reach::Cue::Hazard:reach::cueFor(o->m_objectID);
            if(kind==reach::Cue::None)continue;
            auto b=o->getObjectRect();
            float x=b.origin.x,y=b.origin.y,w=b.size.width,h=b.size.height;
            if(!std::isfinite(x+y+w+h)||w<=0||h<=0||std::abs(y-s.y)>500+h)continue;
            if(x+w<std::min(s.x,end)-s.half||x>std::max(s.x,end)+s.half)continue;
            bool uncertain=o->m_groupCount||o->getRotationX()!=0||o->getRotationY()!=0;
            f.risky|=uncertain||world.risky;
            if(!hazard || s.mode!=4)
                reach::contact(f.cues,kind,s.x,s.y,s.vx,s.half,x,x+w,y,y+h);
            if(!solid&&!hazard)continue;
            f.boxes.push_back({x,x+w,y,y+h,solid,uncertain});
        }
    }
    return !f.boxes.empty()||!f.cues.empty();
}

void learningStart(){
    world.offered[0]=world.offered[1]=-1;
    world.scores.clear();
}
bool learningAvailable(){return world.active && world.active->count;}
void learningReset(){
    world.trace.clear();world.motifs.clear();world.last=-2;world.partnerActive=false;
    world.active=storage().published.load();
}
void learningTick(PlayLayer* pl,int tick,bool lookup) {
    if(!world.ready || world.layer!=pl || !pl->m_objects || pl->m_objects->count()!=world.total ||
       !pl->m_player1 || tick<0 || tick==world.last) return;
    bool dual=pl->m_gameState.m_isDualMode && pl->m_player2;
    bool independent=pl->m_level->m_twoPlayerMode;
    for(int i=0;i<=(independent && dual?1:0);++i) {
        auto p=i?pl->m_player2:pl->m_player1;
        auto x=p->getPositionX();
        int vx=quant(x-world.prevX[i],100);world.prevX[i]=x;
        if(i && !world.partnerActive)continue;
        if(tick%16 || tick!=world.last+1 || !vx || p->m_wasTeleported || p->m_isDashing)continue;
        if(lookup && (!world.active || !world.active->modes[mode(p)]))continue;
        bool risky=world.risky || dual;
        Id motif=0;
        Id shape=geometry(pl,p,risky,&motif,vx);
        if(!shape) continue;
        auto box=p->getObjectRect();
        shape=mix(mix(shape,quant(box.size.width,10)),quant(box.size.height,10));
        if(risky) {
            shape=mix(shape,quant(box.origin.x-x,100));
            shape=mix(shape,quant(box.origin.y-p->getPositionY(),100));
            shape=mix(shape,quant(x,100));
            shape=mix(shape,quant(p->getPositionY(),100));
        }
        if(dual) {
            auto other=i?pl->m_player1:pl->m_player2;
            auto partner=geometry(pl,other,risky);
            if(!partner)continue;
            shape=mix(shape,partner);
            shape=mix(shape,quant(other->m_yVelocity,4));
            auto partnerBox=other->getObjectRect();
            shape=mix(shape,quant(partnerBox.size.width,10));
            shape=mix(shape,quant(partnerBox.size.height,10));
            shape=mix(shape,quant(other->m_vehicleSize,100));
            shape=mix(shape,quant(other->m_gravity,1000));
            shape=mix(shape,quant(other->getPositionX()-x,100));
            shape=mix(shape,mode(other)+8*int(other->m_isUpsideDown));
            shape=mix(shape,quant(other->getPositionY()-p->getPositionY(),.5));
            shape=mix(shape,quant(other->m_yVelocity,4));
        }
        int flags=int(p->m_isUpsideDown)+2*i+4*int(dual)+8*int(independent)+
            16*int(bool(p->m_isOnGround))+32*int(bool(p->m_isOnSlope));
        Context context{world.revision,shape,tick,mode(p),flags,quant(p->m_vehicleSize,100),
                        quant(p->m_gravity,1000),vx,quant(p->m_yVelocity,4),risky};
        if(context.valid() && world.trace.size()<32768){
            world.trace.push_back(context);
            if(motif && !risky) {
                context.geometry=mix(mix(motif,quant(box.size.width,10)),quant(box.size.height,10));
                world.motifs.push_back(context);
            }
        }
    }
    world.partnerActive=independent && dual;
    world.last=tick;
}
void learningCommit(bool solved) {
    auto& s=state();
    if(!s.completed || s.dead || world.trace.empty() || !storage().writer.joinable())return;
    auto const& queue=s.queue;
    if(s.next!=queue.size() || !s.pending[0].empty() || !s.pending[1].empty())return;
    std::vector<Pattern> batch;
    auto collect=[&](auto const& contexts){
        int previous[2]={-40,-40};
        for(auto const& c:contexts) {
            int lane=(c.flags>>1)&1;
            if(c.tick<previous[lane]+32)continue;
            auto it=std::upper_bound(queue.begin(),queue.end(),c.tick,
                [](int t,Input const& in){return t<in.time;});
            Pattern p{c,{},solved};
            for(int steps=0;it!=queue.end() && steps++<32 && it->time<=c.tick+288 && p.offsets.size()<8;++it) {
                if(it->button!=1 || it->p1==bool(lane))continue;
                if(it->down!=(p.offsets.size()%2==0))break;
                p.offsets.push_back(int(std::lround(it->time))-c.tick);
            }
            if(p.offsets.size()%2)p.offsets.pop_back();
            if(!p.valid())continue;
            previous[lane]=c.tick;
            batch.push_back(std::move(p));
            if(batch.size()==2048)break;
        }
    };
    collect(world.trace);
    if(batch.size()<2048)collect(world.motifs);
    storage().submit(std::move(batch));
}
double localFit(std::vector<int> const& e,int tick,bool second,int modeHint=-1) {
    auto const& rows=state().results;
    if(rows.empty() || state().mapsOutdated || state().temporary)return 0;
    std::vector<skill::Target> matched;
    auto edge=std::upper_bound(e.begin(),e.end(),tick);
    std::array<int,9> key{};
    key[0]=1+4*(modeHint+1)+int(second)*2+int((edge-e.begin())%2);
    std::copy_n(edge,std::min<std::ptrdiff_t>(8,e.end()-edge),key.begin()+1);
    if(auto it=world.scores.find(key);it!=world.scores.end())return it->second;
    int previous=-1;
    int scanned=0;
    for(;edge!=e.end() && scanned++<8;++edge) {
        bool down=(edge-e.begin())%2==0;
        int closest=-1;double distance=9.;
        auto row=std::lower_bound(rows.begin(),rows.end(),*edge-8,
            [](auto const& r,int t){return r.time<t;});
        for(;row!=rows.end() && row->time<=*edge+8;++row) {
            if(row->p1==second || row->button!=1 || row->down!=down || row->stale || !row->valid() ||
               row->tag=="roto" || (row->extra && !row->routeChanged && !row->holdChanged) ||
               row-rows.begin()<=previous)continue;
            if(double d=std::abs(row->time-*edge);d<distance){distance=d;closest=int(row-rows.begin());}
        }
        if(closest<0 || (modeHint>=0 && matched.empty() && rows[closest].mode!=modeHint))return 0;
        // Do not bridge an unmodelled press or release on this channel.
        for(int i=previous<0?closest:previous+1;i<closest;++i) {
            auto& in=rows[i];
            if(in.p1!=second && in.button==1 && in.tag!="skip" &&
               (!in.extra || in.routeChanged || in.holdChanged))return 0;
        }
        matched.push_back({*edge-rows[closest].time,&rows[closest].personal,rows[closest].time,down});previous=closest;
    }
    auto score=skill::matchedScore(matched);
    if(world.scores.size()<4096)world.scores.emplace(key,score);
    return score;
}
void rankGuides(std::vector<route::Events>& seeds) {
    if(seeds.size()<3 || state().results.empty() || state().mapsOutdated)return;
    // last-in first-out. Keep the empty baseline and preserve ties.
    auto rate=[](route::Events const& e) {
        double sum=0;int groups=0;
        auto stride=std::max<std::size_t>(8,(e.size()+15)/16);
        for(std::size_t i=0;i<e.size();i+=stride) {
            sum+=localFit(e,e[i]-1,false);++groups;
        }
        return groups?sum/groups:0.;
    };
    std::vector<std::pair<double,route::Events>> ranked;
    for(std::size_t i=1;i<seeds.size();++i)ranked.emplace_back(rate(seeds[i]),std::move(seeds[i]));
    std::stable_sort(ranked.begin(),ranked.end(),[](auto& a,auto& b){return a.first<b.first;});
    for(std::size_t i=0;i<ranked.size();++i)seeds[i+1]=std::move(ranked[i].second);
}
std::vector<int> learnedSeed(std::vector<int> const& base,int tick,bool second) {
    if(tick<=world.offered[second]+8 || world.trace.empty())return {};
    auto const& bank=world.active;
    if(!bank || !bank->count)return {};
    double best=-1.e9;
    route::Events choice;
    int budget=32;
    auto inspect=[&](auto const& trace,bool relative){
        for(auto it=trace.rbegin();it!=trace.rend() && it->tick>=tick-208 && budget>0;++it) {
            if(bool(it->flags&2)!=second || it->tick>tick-8)continue;
            auto bucket=bank->index.find(it->bucket());
            if(bucket==bank->index.end())continue;
            for(auto const& pattern:bucket->second) {
                if(--budget<0)break;
                // Normalized geometry already encodes time. Do not rescale
                // these durations a second time.
                if(relative && (it->risky||pattern.at.risky))continue;
                auto e=adapt(pattern,*it,base,relative);
                if(e.empty() || e==base)continue;
                auto mismatch=std::mismatch(e.begin(),e.end(),base.begin(),base.end());
                if((mismatch.first==e.end() || *mismatch.first>=tick) &&
                   (mismatch.second==base.end() || *mismatch.second>=tick))continue;
                double score=(pattern.solved?2.:0.)-(relative?1.:0.)-std::abs(pattern.at.vx-it->vx)*.05-
                    std::abs(pattern.at.vy-it->vy)*.25+
                    5.*localFit(e,it->tick,second,it->mode);
                if(score>best){best=score;choice=std::move(e);}
            }
        }
    };
    inspect(world.trace,false);
    if(choice.empty())inspect(world.motifs,true);
    if(!choice.empty())world.offered[second]=tick;
    return choice;
}
std::string learningStatus(){
    auto bank=storage().published.load();
    if(storage().error)return "Learning - check local storage";
    if(world.load)return "Loading skill history";
    if(!world.ready)return "Route DNA - indexing level";
    return bank?fmt::format("Route DNA  {} patterns",bank->count):"Route DNA - loading";
}
}
