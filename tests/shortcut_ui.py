"""Exercise the actual shortcut editor and confirmation paths without a Switch."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]
source=(root/'overlay/source/shortcuts_ui.hpp').read_text()
main=(root/'overlay/source/main.cpp').read_text()
feedback=(root/'overlay/source/feedback_ui.hpp').read_text()
def method(start,end,src=source):
    a=src.index(start)
    return src[a:src.index(end,a)]

with tempfile.TemporaryDirectory() as folder:
    cpp=Path(folder)/'editor.cpp'
    cpp.write_text(r'''
#include "menu.hpp"
#include "omni_ini.hpp"
#include "layout.hpp"
#include <functional>
#include <cassert>
#include <atomic>
#include <string>
namespace hot=omnirec::shortcut;
using u8=uint8_t;
using u32=uint32_t;
using u64=uint64_t;
constexpr u64 HidNpadButton_A=1,HidNpadButton_B=2;
struct HidTouchState{};
struct HidAnalogStickState{};
namespace ult { std::atomic<bool> simulatedBack{},simulatedSelect{}; }
const char* tr(const char* text) {return text;}
u32 reserved() {return omnirec::blockedBy(omnirec::UltraDefault);}
int writes=0;
bool fail=false,busy=false;
omnirec::Preferences disk{};
bool sendSettings(u64 request,u32& rc) {
    if(busy) {rc=1;return true;}
    if(fail) {rc=3; return true;}
    ++writes;
    return omnirec::applyUpdate(disk,request);
}
bool open=false;
namespace tsl {
    void goBack() { open=false; }
    namespace elm { enum class TouchEvent {Touch,Hold,Scroll,Release}; }
}
using s32=int;
struct SwapShortcuts {
    std::function<void()> accept;
    int pressed=-1;
'''+method('    static constexpr int Left=', '    unsigned actions[')+method('    static int buttonAt(', '    void draw(Renderer* r)')+r'''
    struct Panel {
        SwapShortcuts& dialog;
'''+method('        bool onTouch(tsl::elm::TouchEvent','\n    };').replace(' override','')+r'''
    };
'''+method('    bool handleInput(u64 down','\n};').replace(' override','')+r'''
} dialog;
namespace tsl {
    template<class T> void changeTo(void*,hot::Set before,unsigned a,unsigned b,std::function<void()> save) {
        assert(!open && before.valid() && a!=b);
        open=true;
        dialog.accept=save;
    }
}
'''+method('static const char* shortcutTitle','// A separate GUI')+r'''
namespace tsl {
    enum class FocusDirection {None,Right};
    using Color=int;
    constexpr int onTextColor=1,unfocusedColor=2,bannerVersionTextColor=3;
}
int errorInk() {return 4;}
namespace ult { const char *CHECKMARK_SYMBOL="✓"; }
u64 now=500,packetTick=500;
u32 packet=1,showCount=1;
u64 uiTime() { return now; }
int shake(u64 age) {return age==20?7:0;}
struct Renderer {
    int x=0;
    u64 since=0;
    static int a(int ink){return ink;}
    int getVerticalCenterBaseline(int y,int h,int font){return y+(h+font)/2;}
    auto getTextDimensions(const std::string&,bool,int font){return std::pair{16*font,0};}
};
void paintLine(Renderer *r,const layout::Line& f,int x,int y,int ink,u64 since,int top,int bottom) {
    assert((f.text=="Stop recording first" || f.text=="Switch to Custom") && f.width==134 && f.overflow==90);
    assert(x>=78 && x+f.width<235 && y==72 && top==0 && bottom==97 && ink==errorInk());
    r->x=x; r->since=since;
}
'''+method('struct RecordingLockNotice','static void drawLogo',main)+r'''
namespace fb=omnirec::feedback;
struct SettingItem {
    layout::Line value{};
    int m_listItemHeight=70;
    int getX(){return 10;}
    int getY(){return 120;}
    int getWidth(){return 372;}
    void setValue(const char* s,bool faint) {
        value={s,20,60};
        assert(faint==(value.text=="Off"));
    }
    virtual void drawValue(Renderer *r,s32,bool) { r->x=-1; }
};
template<class T> struct AutoRow : T {};
void paintLine(Renderer *r,const layout::Line& line,int x,int y,int color,u64 since) {
    assert((line.text=="Default" || line.text=="Off") && y==165 && color==errorInk());
    r->x=x;
    r->since=since;
}
'''+method('class FeedbackSwitch :','\n};',feedback)+r'''
};
namespace ult {
    void convertComboToUnicode(std::string& label) {
        assert(label!="CAPTURE");
        if(label=="ZL+ZR+DRIGHT") label="ZL+ZR+→";
    }
}
std::string formatLabel(const char*,const std::string& value) {return value+" s";}
'''+method('static std::string glyph','static u32 entryKeys',main)+method('struct PageDetail','static void setPageHeader',main)+r'''
struct Frame { PageDetail detail; };
struct KeyChoice {
    bool red=false,hidden=false,disabled=false,muted=false;
    std::string text,value,message;
    void setText(std::string t) {text=t;message.clear();}
    void setValue(std::string v,int=0) {value=v;}
    void setValueAndIndex(int) {}
    void setRadioSelector(bool) {}
    void error(const char* s) {message=s;}
    void invalidate() {}
    void shakeHighlight(tsl::FocusDirection,bool) {}
    void alert(bool on) {red=on;}
};
void lockFeedback(KeyChoice* row,bool locked) {row->disabled=locked;}
struct Editor {
    u32 config=disk.config;
    hot::Set set=disk.bindings;
    u8 status=0;
    unsigned index=0;
    Frame page,*frame=&page;
    KeyChoice rows[omnirec::KeyCount],third,mode,bar,heading,sys,chords,container;
    KeyChoice *trigger=&mode,*duration=&bar,*title=&heading,*captureTitle=&sys,*combos=&chords;
    KeyChoice *list=&container,*triple=&third,*focus=trigger;
    KeyChoice* keys[omnirec::KeyCount]{};
    KeyChoice* getFocusedElement() {return focus;}
    void requestFocus(KeyChoice* row,tsl::FocusDirection,bool) {focus=row;}
    Editor(unsigned n) : index(n) {
        for(auto k:hot::order) if(!(reserved()&(1u<<k))) keys[k]=&rows[k];
        refresh();
    }
'''+method('    hot::Binding draft','\npublic:')+r'''
};
int main() {
    using omnirec::Capture;
    const auto start=disk.bindings.pack();
    assert(glyph(Capture)=="\uE0F5");
    assert(glyph(0)=="Off" && glyph(6)=="ZL+ZR+→");
    for(auto b:disk.bindings.action) {
        const auto label=recordingShortcut(omnirec::showRecord(disk.config,b),b.taps);
        assert(label==keyLabel(b) && label.starts_with("\uE0F5 · "));
    }
    auto press=[](u64 key) {
        assert(open && dialog.handleInput(key,0,{},{},{}) && !open);
    };
    // Touch targets follow the painted footer. Crossing the divider or dragging cancels.
    using Touch=tsl::elm::TouchEvent;
    SwapShortcuts::Panel panel{dialog};
    const int y=(dialog.Footer+dialog.Bottom)/2;
    const int left=dialog.Center-dialog.Width/4,right=dialog.Center+dialog.Width/4;
    auto touch=[&](Touch t,int x,int initial) {panel.onTouch(t,x,y,0,0,initial,y);};
    for(int x:{left,right}) {
        touch(Touch::Touch,x,x);
        assert(dialog.pressed==(x==right));
        touch(Touch::Release,x,x);
        assert(ult::simulatedBack.exchange(false)==(x==left));
        assert(ult::simulatedSelect.exchange(false)==(x==right));
        assert(dialog.pressed==-1);
    }
    touch(Touch::Touch,left,left);
    touch(Touch::Release,right,left);
    touch(Touch::Touch,right,right);
    touch(Touch::Scroll,right,right);
    touch(Touch::Release,right,right);
    assert(!ult::simulatedBack && !ult::simulatedSelect);
    assert(dialog.buttonAt(right,dialog.Footer-1)==-1 && dialog.buttonAt(right,dialog.Bottom)==-1);
    // A conflicting mode change must never silently move, swap or persist a shortcut.
    {
        Editor e(hot::Pause);
        auto& cap=e.rows[Capture];
        assert(e.mode.value=="Press" && e.bar.disabled && !e.third.hidden);
        const auto& preview=e.page.detail;
        assert(preview.text=="\uE0F5 · Double tap" && preview.ink==tsl::onTextColor);
        assert(e.heading.value.empty());
        assert(cap.text=="\uE0F5 · Double tap" && cap.value=="✓");
        assert(e.third.text=="\uE0F5 · Triple tap" && e.third.value=="Save replay");
        e.choose(Capture,2);
        assert(!open && !writes && e.current().taps==2);
        e.cycle();
        assert(e.current().key==Capture && e.mode.value=="Hold" && !e.bar.disabled);
        assert(e.third.hidden && cap.text=="\uE0F5" && cap.red && cap.value=="Start / Stop");
        assert(!e.expires && e.heading.message=="Shortcut in use · Not saved");
        assert(preview.text=="\uE0F5 · 1.5 s" && preview.ink==errorInk());
        e.adjustHold(6,false);
        assert(preview.text=="\uE0F5 · 3 s" && e.current().step==3 && !writes);
        e.adjustHold(6,true);
        assert(preview.ink==errorInk() && e.current().step==6 && !writes);
        e.choose(Capture);
        e.choose(Capture,3);
        assert(!writes && !open && e.current().step==6 && cap.red);
        assert(e.set.pack()==start && disk.bindings.pack()==start && e.config==disk.config);
    }
    // Back discards the local draft. Reopening the same page shows the saved mode.
    Editor e(hot::Pause);
    assert(e.current().click() && e.current().step==3 && !e.rows[Capture].red);
    e.choose(Capture,3);
    assert(open && !writes && e.set.pack()==start);
    press(HidNpadButton_B);
    assert(!writes && e.set.pack()==start);
    e.choose(Capture,3);
    press(HidNpadButton_A);
    assert(writes==1 && e.set.action[1].taps==3 && e.set.action[2].taps==2);
    assert(e.third.value=="✓" && e.set.pack()==disk.bindings.pack());
    assert(e.page.detail.text=="\uE0F5 · Triple tap" && e.heading.value.empty());
    const auto previous=e.set;
    e.cycle();
    assert(!open && e.current().key==Capture && e.current().trigger==hot::Long);
    auto duration=e.current();
    duration.step=5;
    e.change(duration);
    e.choose(1); // Reserved by Ultrahand.
    assert(!open && e.set.pack()==previous.pack() && writes==1);
    fail=true;
    e.choose(6);
    assert(!open && e.rows[Capture].red && e.heading.message=="Settings not saved");
    assert(e.current().step==5 && e.set.pack()==previous.pack() && disk.bindings.pack()==previous.pack());
    fail=false;
    e.choose(6);
    assert(writes==2 && e.current().key==6 && e.current().step==5 && !e.rows[Capture].red);
    assert(e.heading.message.empty() && e.set.pack()==disk.bindings.pack());
    assert(e.page.detail.text=="ZL+ZR+→ · 2.5 s" && e.page.detail.ink==tsl::onTextColor);
    for(unsigned i:{0,2}) assert(e.set.action[i].bits()==previous.action[i].bits());
    e.cycle();
    assert(!e.current().enabled() && e.third.hidden && e.rows[Capture].disabled);
    assert(e.captureTitle->muted && e.combos->muted);
    assert(e.page.detail.text=="No shortcut" && e.page.detail.ink==tsl::unfocusedColor);
    const int saved=writes;
    e.choose(3);
    assert(!open && writes==saved && !e.current().enabled());
    e.cycle();
    assert(e.current().key==6 && e.current().trigger==hot::Tap && !e.third.hidden);
    e.choose(1);
    assert(!open && e.current().key==6 && e.heading.message=="Shortcut already in use");
    e.index=hot::Record;
    const auto original=e.set;
    e.choose(6);
    fail=true;
    press(HidNpadButton_A);
    assert(e.set.pack()==original.pack() && disk.bindings.pack()==original.pack());
    assert(e.heading.message=="Settings not saved" && !recordingLock.pressed);
    fail=false;
    busy=true;
    e.choose(6);
    press(HidNpadButton_A);
    assert(e.set.pack()==original.pack() && disk.bindings.pack()==original.pack());
    assert(e.heading.message.empty() && recordingLock.pressed==now);
    Renderer r;
    auto draw=[&](){return drawRecordingLock(&r,85,72,now);};
    now+=20;
    assert(draw() && r.x==92 && r.since==500);
    packet=3;
    now+=1000;
    assert(warnIfRecording(1));
    now+=20;
    assert(draw() && r.x==92 && r.since==500); // only the shake restarts
    now+=2400;
    assert(draw()); // allow a full scroll before restoring the frozen clock
    now+=1000;
    assert(!draw() && !recordingLock.pressed);
    for(unsigned scene:{1,2,3,4,11,12,13,14,15}) {
        packet=scene;
        assert(warnIfRecording(1) && draw());
        packet=5;
        assert(!draw());
    }
    packet=3;
    assert(warnIfRecording(1)); ++showCount;
    assert(!draw());
    assert(warnIfRecording(1)); packet=0; packetTick=++now;
    assert(!draw());
    FeedbackSwitch row;
    auto valueX=[&](){row.drawValue(&r,0,false);return r.x;};
    for(auto mode:{fb::Mode::Default,fb::Mode::Off}) {
        row.showMode(mode);
        assert(valueX()==-1);
        row.rejectEdit();
        packetTick=++now;
        assert(draw() && recordingLock.custom);
        if(mode==fb::Mode::Default) now+=5000; // stay on the preview page
        assert(valueX()==303 && r.since==now);
        now+=20;
        assert(valueX()==310);
        row.rejectEdit();
        assert(valueX()==303);
        now+=20;
        assert(draw() && r.x==92 && valueX()==310);
        now+=5000;
        assert(!draw() && valueX()==-1);
        row.rejectEdit(); ++showCount;
        assert(!draw() && valueX()==-1);
        row.rejectEdit();
        row.showMode(fb::Mode::Custom);
        assert(valueX()==-1);
        recordingLock={};
    }
    busy=false;
    e.choose(6);
    press(HidNpadButton_A);
    assert(e.set.pack()==original.exchanged(0,1).pack());
    assert(omnirec::modeOf(e.config)==6 && !omnirec::holdStep(e.config));
    e.choose(2);
    e.index=hot::Replay;
    e.focus=e.keys[12];
    e.choose(12);
    assert(!open && e.heading.message=="Shortcut already in use" && e.focus->red);
    assert(e.current().key==Capture);
    // Even with a free triple tap, a conflicting double tap stays put until selected manually.
    e.index=hot::Pause;
    e.cycle();
    assert(!e.current().enabled());
    const int off=writes;
    e.cycle();
    assert(e.current().click() && e.current().taps==2 && !open && writes==off);
    assert(e.rows[Capture].red && !e.third.red && !disk.bindings.action[1].enabled());
    e.choose(Capture,3);
    assert(e.current().taps==3 && !e.rows[Capture].red && writes==off+1);
    assert(e.set.valid() && disk.bindings.pack()==e.set.pack());
    // Both tap rows occupied: no implicit swap or write even when the other row is picked.
    disk={};
    Editor record(hot::Record);
    record.cycle();
    const int disabled=writes;
    record.cycle();
    assert(record.rows[Capture].red && !record.third.red && record.current().taps==2);
    record.choose(Capture,3);
    assert(!record.rows[Capture].red && record.third.red && record.current().taps==3);
    assert(!open && writes==disabled && !disk.bindings.action[hot::Record].enabled());
    record.cycle();
    assert(record.third.hidden && !record.third.red && record.current().trigger==hot::Long);
    assert(writes==disabled+1 && record.set.pack()==disk.bindings.pack());
    // The preview follows a drag, even if it ends back at the original position.
    const int beforeDrag=writes;
    record.adjustHold(1,false);
    assert(record.page.detail.text=="\uE0F5 · 0.5 s" && writes==beforeDrag);
    record.adjustHold(3,true);
    assert(record.page.detail.text=="\uE0F5 · 1.5 s" && writes==beforeDrag);
    record.adjustHold(4,true);
    assert(record.page.detail.text=="\uE0F5 · 2 s" && writes==beforeDrag+1);
    assert(disk.bindings.action[hot::Record].step==4 && record.heading.value.empty());
}
''')
    exe=Path(folder)/'editor'
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',root/'overlay/source',cpp,'-o',exe],check=True)
    subprocess.run([exe],check=True)
print('Shortcut editor: dialog touch bounds, fixed live preview, gesture rows, conflict drafts, no IPC until valid, back, swaps, reserved keys, failed write OK')
