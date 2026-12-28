#include "../src/Optimizer.hpp"
#include "../src/AnalysisPlan.hpp"
#include <cassert>
struct Input { double time; bool down; bool p1=true; int button=1; bool hold=false; };
struct Row {
    double time;
    bool extra=false, joined=false;
    double move=0,chainHi=0,window=2,early=2,late=2;
    bool stale=false,p1=true,down=true;
    int button=1;
    bool valid() const {return true;}
};
int main() {
    using namespace afw;
    std::vector<Input> original{{2,true},{8,false},{11,true},{15,false},{20,true},{28,false},{35,true},{40,false},{60,true},{67,false}};
    std::vector<Row> rows{{2},{11,false,true},{20,true},{35,false,false,1.5,4},{60}};
    auto job=opt::plan(original,rows);
    assert(job.edits.size()==3);
    std::vector<Input> out;
    assert(job.next() && opt::render(original,job,out));
    assert(out.size()==6 && out[1].time==15 && out[2].time==35);
    job.report(false); // both removals together fail
    assert(job.next() && opt::render(original,job,out));
    assert(out.size()==8 && out[1].time==15);
    job.report(true);
    assert(job.next() && opt::render(original,job,out));
    assert(out.size()==6);
    job.report(false);
    assert(job.next() && opt::render(original,job,out));
    assert(out.size()==8 && out[4].time==36.5 && out[5].time==41.5);
    job.report(true);
    assert(!job.next() && job.accepted.size()==2);
    assert(original.size()==10 && original[6].time==35);
    rows[3].chainHi=2;
    assert(opt::plan(original,rows).edits.size()==2);
    original[1].p1=false;
    plan::BufferCheck test;
    assert(!plan::joinHold(original,2,test));
    original[1].p1=true;
    assert(plan::joinHold(original,2,test) && test.previous==1 && test.start==8);
    std::vector<Input> dual{{2,true},{5,false},{6,true,false},{8,false,false},{12,true},{20,false}};
    assert(plan::joinHold(dual,4,test) && test.previous==1);
    assert(!plan::joinHold(dual,2,test));
    auto conflict=opt::plan(dual,std::vector<Row>{{2,true},{12,false,true}});
    assert(conflict.next() && !opt::render(dual,conflict,out));
    conflict.report(false);
    assert(conflict.next() && opt::render(dual,conflict,out));
    assert(!out[0].p1 && !out[1].p1 && out[2].p1);
}
