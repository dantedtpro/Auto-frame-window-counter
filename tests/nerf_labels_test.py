"""Compile the real popup label helper and its calls with minimal UI stubs."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

popup = Path("src/SmartNerf.cpp").read_text().split("class NerfPopup :", 1)[1]
helper = popup[popup.index("    CCLabelBMFont* text("):popup.index("    template<class Fn>")]
calls = [line for line in popup.splitlines() if "text(" in line and "CCLabelBMFont* text(" not in line]
assert len(calls) == 4
code = r"""
#include <string>
#include <cassert>
namespace fmt {
template<class... T> std::string format(char const*, T...){return "press";}
}
struct Point {float x,y;};
constexpr int kCCTextAlignmentCenter=0;
struct CCLabelBMFont {
    float scale=0;
    static CCLabelBMFont* create(char const*,char const*) {
        static CCLabelBMFont labels[4];
        static int i=0;
        return &labels[i++];
    }
    void setPosition(Point){}
    void setAlignment(int){}
    void limitLabelWidth(float,float value,float){scale=value;}
};
struct Layer {void addChild(CCLabelBMFont*){}};
struct PopupTest {
    Layer layer,*m_mainLayer=&layer;
    CCLabelBMFont *target,*status,*detail;
""" + helper + """
    void run() {
        struct {bool p1; int button; double time;} r{true,1,100};
""" + "\n".join(calls) + """
        assert(target->scale==.4f && status->scale==.36f && detail->scale==.29f);
    }
};
int main(){PopupTest{}.run();}
"""
with TemporaryDirectory() as folder:
    out = Path(folder) / "labels"
    subprocess.run(["g++","-std=c++23","-x","c++","-","-o",out],input=code,text=True,check=True)
    subprocess.run([out],check=True)
