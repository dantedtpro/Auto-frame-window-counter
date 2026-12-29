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
    assert(repeatNote(3,4,3,1,12).find("Same timing")!=std::string::npos);
    assert(repeatNote(3,3,4,1,12).find("Two trials")!=std::string::npos);
    assert(repeatNote(12,13,14,4,20).find("Three runs")!=std::string::npos);
    assert(splitNote({-5,-4,0,1},1).find("equal")!=std::string::npos);
    assert(repeatNote(3,3,3,1,12).empty());
    assert(repeatNote(0,11,1,1,12).empty());
    assert(repeatNote(11,12,11,1,12).empty());
    assert(sampleNote({3,4,3.5,4,3,4,3},4).find("Fluctuates")!=std::string::npos);
}
