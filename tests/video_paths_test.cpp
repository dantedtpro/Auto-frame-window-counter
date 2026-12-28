#include "../src/VideoPaths.hpp"
#include <cassert>
int main(){
    using afw::video::safe;
    assert(safe("C:\\Program Files\\ffmpeg.exe"));
    assert(safe("D:/Music & Sounds/test.mp3"));
    for(auto s:{"ffmpeg","../file","C:/%TEMP%/foo","C:/x!tmp!","C:/x\" & echo","C:/x\ny","C:/x:stream","//remote/share/file","C:/dir/"})
        assert(!safe(s));
}
