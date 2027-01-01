#include "../src/Probability.hpp"
#include <cassert>
#include <iostream>
using namespace afw::skill;
int main(){
    std::atomic<bool> cancel=false;
    Data d;
    d.main={0,4,{-4,-3,0,1,2,3,4,8}};
    assert(!d.main.hit(-.5) && d.main.hit(2));
    d.nextTime=200;d.following={{0,4,{0}}};
    for(int i=1;i<=16;++i)d.observe({Id(i),i%2?0.:3.,false});
    Cursor ordered;
    assert(ordered.accept(d,105,true,{1,0,false}));
    assert(!ordered.accept(d,100,false,{1,0,false}));
    assert(!ordered.accept(d,102,true,{1,0,false}));
    auto src=d.encode();assert(Data::decode(src).encode()==src);
    assert(Data::decode("2 "+src).samples.empty());
    assert(Data::decode(src.substr(0,src.size()-1)).samples.empty());
    std::vector<Edge> edges={{100,0,4,1,true,true,d},{200,0,4,1,true,true,d}};
    auto out=simulate(edges,true,cancel);
    assert(out && out->all.enough() && out->complete && out->all.hits>900 && out->all.hits<1150);
    // Perfectly coupled outcomes yield ~50%, not the 25% product.
    assert(out->all.hits==out->clicks[0].hits && out->sections[1].hits==out->all.hits);
    assert(simulate(edges,true,cancel)==out);
    edges[0].data.following.front().ok.clear();
    assert(!simulate(edges,true,cancel)->all.hits);
    edges[1].data.samples.resize(7);
    assert(!simulate(edges,false,cancel)->all.enough());
    std::vector<Edge> chain;
    for(int i=0;i<9;++i)chain.push_back({100.+100*i,0,4,1,true,true,d,1000});
    auto linked=simulate(chain,true,cancel);
    assert(linked->all.hits==linked->clicks.front().hits);
    for(auto& x:chain.back().data.samples)x.death=963;
    auto died=simulate(chain,true,cancel);
    assert(!died->all.hits && !died->sections[4].hits && died->clicks.back().hits);
    assert(Data::decode(chain.back().data.encode()).samples.back().death==963);
    assert(Data::decode("1 1 12 0 0 0 0 0 1 1 0 1").samples.at(0).death==-1);
    for(auto& x:chain.back().data.samples)x.attempt+=100;
    assert(!simulate(chain,true,cancel)->complete);
    auto broken=d;
    broken.following[0].ok.clear();
    assert(matchedScore({{0,&broken,100,true},{0,&d,200,true}})==-.5);
    cancel=true;assert(!simulate(edges,true,cancel));
    assert(matchedScore({{0,&d},{0,&d}})>matchedScore({{6,&d},{0,&d}}));
    Rhythm rhythm;
    auto e=d;
    for(auto& x:e.samples)x.delta-=4;
    rhythm.add(4,d,e);
    assert(rhythm.score(4,{10,17},0)<rhythm.score(4,{10,30},0));
    std::cout<<"Paired survival "<<out->all.hits<<"/2048\n";
}
