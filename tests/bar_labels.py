"""Run the overlay slider draw method against a minimal renderer."""
from pathlib import Path
import subprocess, tempfile

source=(Path(__file__).resolve().parents[1]/'overlay/source/controls.hpp').read_text()
bar=source[source.index('template<class Base>\nclass LocalBar'):source.index('// Leave enough')]
with tempfile.TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'bar.cpp'
    cpp.write_text(r'''
#include <cassert>
#include <string>
namespace tsl { constexpr int defaultTextColor=1, selectedTextColor=2; }
namespace ult { constexpr bool useSelectionText=true; }
struct Renderer { std::string text; int color=0; };
namespace layout {
    int width(Renderer*,const std::string& s,int) {return s.size()*9;}
    std::string fit(Renderer*,const std::string& s,int room,int) {
        assert(room>0); return s;
    }
}
void paintLine(Renderer* r,const std::string& s,int,int,int color) {
    r->text=s; r->color=color;
}
struct Slider {
    std::string m_labelShown,m_valuePart;
    bool m_focused=false;
    int barX(){return 75;}
    int getWidth(){return 400;}
    int getY(){return 200;}
    virtual void draw(Renderer*) {assert(m_labelShown.empty());}
};
''' + bar + r'''
int main(){
    LocalBar<Slider> b;
    for(auto name:{"长按触发时长","连击间隔","录制倒计时","倒计时透明度","录制胶囊","胶囊透明度"}){
        b.m_labelShown=name;
        for(bool focused:{false,true,false}){
            Renderer r;
            b.m_focused=focused;
            b.m_valuePart=focused?"180 ms":"35%";
            b.draw(&r);
            assert(r.text==name && b.m_labelShown==name);
            assert(r.color==(focused?2:1));
        }
    }
}
''')
    exe=Path(tmp)/'bar'
    subprocess.run(['c++','-std=c++20',cpp,'-o',exe],check=True)
    subprocess.run([exe],check=True)
print('Slider labels survive redraws and focus changes OK')
