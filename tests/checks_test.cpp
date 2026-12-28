#include "../src/AnalysisPlan.hpp"
#include <cassert>
struct Input { double time; int button=1; bool p1=true, down=true; };
int main() {
    using namespace afw::plan;
    std::vector<Input> run{{1},{4,1,true,false},{7,1,false,true},{7.5}};
    assert(earlyHold(run,0)==0);
    assert(earlyHold(run,1)==0);
    assert(earlyHold(run,3)==5);
    run[1].time=6.5;
    assert(earlyHold(run,3)==0);
    run[3].button=2;
    assert(earlyHold(run,3)==0);
    assert(shorterRelease(3,7,1)==4);
    assert(shorterRelease(3,4,1)==0);
    assert(shorterRelease(3,3.5,8)==3.125);
    assert(shorterRelease(3,3.125,8)==0);
    BufferCheck b;
    b.start=8;
    b.omitted(10,true);
    b.omitted(11,false);
    b.omitted(12,false);
    assert(b.effect==11);
    b.held(9,true);
    assert(!b.confirmed(true));
    b.held(11,true);
    assert(b.confirmed(true) && !b.confirmed(false));
    b.held(12,false);
    assert(!b.confirmed(true));
    BufferCheck different;
    different.start=8;
    different.omitted(11,false);
    different.held(9,false);
    different.held(11,true);
    assert(!different.confirmed(true));
    for(int editor=0;editor<2;++editor) for(int enabled=0;enabled<2;++enabled)
    for(int replay=0;replay<2;++replay) {
        assert(!showRings(editor,enabled,replay,true,false));
        assert(!showRings(editor,enabled,replay,false,true));
        assert(showRings(editor,enabled,replay,false,false)==bool(editor?enabled:replay));
    }
}
