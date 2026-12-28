#include "../src/Notes.hpp"
#include <cassert>
using namespace afw;
int main(){
    assert(sampleNote({3,4,3,4,3},5).find("(3) or (4)")!=std::string::npos);
    assert(sampleNote({0,11,0,11,0},4).empty());
    assert(sampleNote({2,2,3,2,2},4).empty());
    assert(sampleNote({2,2,3,3,3},4).empty());
    assert(splitNote({0,1,2,5,6},1).find("separated by 2 frames")!=std::string::npos);
    assert(splitNote({0,1,4,6},1).empty());
    struct R {double time;std::string note,tag;bool down=true,stale=false;};
    std::vector<R> v{{0,"A",""},{200,"B","*"},{4000,"B","*"},{7000,"C",""},{11000,"D",""},{15000,"E",""},{20000,"F",""}};
    limitNotes(v);
    assert(v[0].note.empty() && v[2].note.empty() && v[6].note.empty() && v[5].note=="E");
}
