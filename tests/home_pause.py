"""Run the home page's actual X input path and status hint with a mock recorder."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]
src=(root/'overlay/source/main.cpp').read_text().split('class Menu : public tsl::Gui {',1)[1]
def part(start,end):
    a=src.index(start)
    return src[a:src.index(end,a)].replace(' override','')

with tempfile.TemporaryDirectory() as folder:
    cpp=Path(folder)/'home.cpp'
    cpp.write_text(r'''
#include "record_hold.hpp"
#include "layout.hpp"
#include <atomic>
#include <cassert>
using u64=uint64_t;
using u32=uint32_t;
struct FeedbackAvailability {
    static unsigned inputSlot(u64 mask){assert(mask==4);return 9;}
};
struct HidTouchState {};
struct HidAnalogStickState {};
struct History {};
constexpr u64 HidNpadButton_X=4,KEY_A=1,KEY_RIGHT=16,ALL_KEYS_MASK=255;
unsigned showCount=1;
namespace ult {
    std::atomic<bool> simulatedNextPage{};
    u64 now=0;
    u64 nowNs(){return now;}
}
u64 armGetSystemTick(){return ult::now;}
u64 armNsToTicks(u64 n){return n;}
namespace tsl {
    using Color=int;
    namespace style::color { constexpr int ColorHighlight=1; }
    template<class T> void changeTo(){assert(false);}
}
namespace menuCard {constexpr int PauseAmber=2;}
const char* tr(const char* text){return text;}
struct Renderer {
    std::string text;
    int ink=0,fill=0;
    static int a(int color){return color;}
    auto getTextDimensions(const std::string& t,bool,int size){return std::pair{t.size()*size/2,0};}
    void drawRect(int x,int y,int w,int h,int color) {
        assert(x>=16 && x+w<=347 && y==30 && h==3 && color==menuCard::PauseAmber);
        fill=w;
    }
};
void paintLine(Renderer* r,const layout::Line& f,int x,int y,int ink) {
    assert(x+f.width==363-16 && y==25 && !f.overflow);
    r->text=f.text;
    r->ink=ink;
}
struct Button {
    bool isLocked=false,touch=false;
    bool touchHeld(){return touch;}
    bool isTouchHolding(){return touch;}
    bool advance(u64,u64,bool,unsigned){return false;}
};
struct Menu {
    Button rows[4],*action=&rows[0],*focus=nullptr;
    Button* getFocusedElement(){return focus;}
    struct {
        bool view=false;
        bool viewing(){return view;}
        bool toggle(){view=!view;return true;}
        bool hint(){return !view;}
        void reset(){view=false;}
    } last;
    omnirec::Info info{};
    bool online=true,starting=false,requestPending=false,saveStart=false,remoteToggle=false;
    u64 noticeUntil=0,next=0;
    std::string message;
    unsigned packet=0,queries=0,commands=0,command=0;
    void notice(const char*){assert(false);}
    bool refreshForInput(){
        ++queries;
        if(remoteToggle) info.videoFlags^=128;
        return true;
    }
    int server=0;
    bool serviceDispatchIn(int*,unsigned id,unsigned cmd){
        assert(id==28); ++commands; command=cmd; return false;
    }
    bool R_FAILED(bool error){return error;}
'''+part('    enum class StatusHint','    std::string idleError')+part('    bool canPause()', '    bool drawAnimation(')+part('    bool handleInput(u64 down','    void update()')+r'''
    void input(unsigned ms,u64 down,u64 held) {
        ult::now=ms*1000000ull;
        handleInput(down,held,{},{},{});
    }
    Renderer draw(){
        Renderer r;
        drawStatusHint(&r,0,25,363,last.viewing(),omnirec::paused(info));
        return r;
    }
    Menu(){info.active=info.enabled=1;info.height=720;}
};
int main() {
    constexpr auto X=HidNpadButton_X;
    for(int row=-1;row<4;++row) for(bool paused:{false,true}) {
        Menu m;
        if(row>=0) m.focus=&m.rows[row];
        if(paused) m.info.videoFlags=128;
        const auto initial=m.draw();
        assert(initial.text==(paused?"Hold  to resume":"Hold  to pause"));
        assert(initial.ink==(paused?menuCard::PauseAmber:tsl::style::color::ColorHighlight));
        m.input(0,X,X);
        m.input(250,0,X);
        assert(m.draw().fill==m.statusHint.width/2);
        m.input(499,0,X);
        assert(!m.queries && !m.commands && !m.last.viewing());
        m.input(500,0,X);
        assert(m.queries==1 && m.commands==1 && !m.draw().fill);
        assert((m.command&255)==(paused?omnirec::ResumeRecording:omnirec::PauseRecording));
        assert(m.command>>8==9);
        m.input(1200,X,X);
        assert(m.commands==1);
    }
    for(int blocked=0;blocked<8;blocked++) {
        Menu m;
        if(blocked==0) m.info.active=2;
        if(blocked==1) m.info.height=0;
        if(blocked==2) m.saveStart=true;
        if(blocked==3) m.online=false;
        if(blocked==4) m.requestPending=true;
        if(blocked==5) m.action->touch=true;
        if(blocked==6) m.remoteToggle=true;
        if(blocked==7) m.packet=10;
        m.input(0,X,X);
        if(!m.canPause()) assert(m.draw().text.empty());
        m.input(510,0,X);
        assert(!m.commands);
    }
    Menu m;
    m.input(0,X,X); ++showCount; m.input(600,0,X);
    assert(!m.commands && !m.draw().fill);
    m.input(620,0,0);
    m.info.active=0;
    assert(m.draw().text==" Last recording");
    m.input(700,X,X); m.input(701,0,0);
    assert(m.draw().text==" Current status");
    m.input(800,X,X);
    assert(!m.commands && !m.last.viewing());
}
''')
    exe=cpp.with_suffix('')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',root/'overlay/source',cpp,'-o',exe],check=True)
    subprocess.run([exe],check=True)
print('Home X: all four rows and no focus, right-aligned hint, progress, pause/resume, stale holds and idle review OK')
