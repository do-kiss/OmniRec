"""Drive the real timer picker, touch/keyboard handlers and commit gate on the host."""
from pathlib import Path
import subprocess, tempfile
source=Path(__file__).resolve().parents[1]/'overlay/source'
page=(source/'stop_timer.hpp').read_text()
home=(source/'main.cpp').read_text()
def section(start,end,text=page):
    i=text.index(start)
    return text[i:text.index(end,i)]

code=r'''
#include "timer_picker.hpp"
#include <atomic>
#include <algorithm>
#include <cassert>
#include <functional>
#include <cstdio>
#include <string>
using u64=uint64_t;
using u32=uint32_t;
using omnirec::timer::Picker;
using omnirec::timer::QuickPicks;
QuickPicks disk{};
unsigned pickWrites=0;
bool writable=true;
u32 packet=0,requests=0;
constexpr u64 HidNpadButton_A=1,HidNpadButton_B=2,HidNpadButton_X=4,HidNpadButton_Y=8;
constexpr u64 KEY_LEFT=16,KEY_RIGHT=32,KEY_UP=64,KEY_DOWN=128;
struct HidTouchState{};
struct HidAnalogStickState{};
unsigned showCount=1,back=0,writes=0,saved=0;
u64 now=100;
bool busy=false;
u64 uiTime(){return now;}
namespace tsl {
    void goBack(){++back;}
    namespace elm {enum class TouchEvent {Touch,Hold,Release};}
}
namespace ult {std::atomic<bool> simulatedNextPage{},isHidden{};}
const char* tr(const char* key){return key;}
'''+section('struct RecordingLockNotice','static constexpr int BylineWidth',home)+r'''
void triggerSettingsFeedback(){}
bool sendSettings(u64 request,u32& rc) {
    ++requests;
    if(busy) {rc=1;return true;}
    if((request>>56)==omnirec::timer::PicksOption) {
        if(!writable) return false;
        disk=omnirec::timer::unpackPicks(request);
        ++pickWrites;
        return true;
    }
    omnirec::Preferences p{};
    assert(omnirec::applyUpdate(p,request));
    saved=p.stopSeconds;
    ++writes;
    return true;
}
namespace timerPaint {
namespace tsl {struct Color {unsigned rgb,a;};}
struct Renderer {
    static inline unsigned opacity=15,captureFloor=0;
    static tsl::Color a(tsl::Color c) {
        c.a=captureFloor?std::max(c.a,captureFloor):std::min(c.a,opacity);
        return c;
    }
};
'''+section('    static tsl::Color fade(', '    // Incoming')+r'''
void check() {
    for(unsigned rgb:{0xaaa,0xdf0,0xfff}) for(unsigned alpha=0;alpha<=15;++alpha) {
        for(unsigned floor:{0,14,15}) {
            Renderer::captureFloor=floor;
            auto c=fade({rgb,15},alpha);
            assert(c.rgb==rgb && c.a==alpha);
        }
        Renderer::captureFloor=0;
        for(unsigned limit=0;limit<=15;++limit) {
            Renderer::opacity=limit;
            assert(fade({rgb,15},alpha).a==std::min(alpha,limit));
        }
    }
}
}
namespace tsl {using Color=unsigned;}
namespace menuCard {constexpr unsigned PauseAmber=0xf3bf;}
struct SubmenuRow {
    std::string title,value;
    bool isLocked=false;
    unsigned color=0,changes=0;
    SubmenuRow(const char* t,const char* v):title(t),value(v){}
    void setSubmenuTitle(const char* t){title=t;}
    void setValue(const std::string& v,bool){value=v; ++changes;}
    void setValueColor(unsigned c){color=c;}
    void clearValueColor(){color=0;}
};
'''+section('static std::string duration(', 'static std::string sizeText(',home)+section('class StopTimerRow :','    void draw(Renderer* r)',home)+r'''
};
struct Home {
    StopTimerRow row;
    StopTimerRow* timerRow=&row;
    bool starting=false,requestPending=false,saveStart=false,online=true,absent=false;
    omnirec::Info info{};
    bool showSnapshot() const {return online;}
'''+section('    void syncTimer()', '    void lockSaving()',home)+r'''
};
struct Page {
'''+section('    using Picks','    static std::string digits')+section('    struct ChipRect','    void draw(Renderer* r,int x')+section('    bool touch(','    struct Body')+section('    ~TimerPage()', '    tsl::elm::Element* createUI()').replace('~TimerPage','~Page').replace(' override','')+section('    bool handleInput(','\n};').replace(' override','')+r'''
    explicit Page(Picks initial={},unsigned seconds=0):picker(initial),stored(initial),limit(seconds),changed([](unsigned value){assert(saved==value);}){syncMode();}
    void tap(int x,int y) {
        touch(tsl::elm::TouchEvent::Touch,x,y,378);
        touch(tsl::elm::TouchEvent::Release,x,y,378);
    }
    void key(u64 down,u64 held=0) {handleInput(down,held,{},{},{});}
};
int main() {
    timerPaint::check();
    Home m;
    auto& row=m.row;
    m.info.stopSeconds=180;
    m.syncTimer();
    assert(row.title=="Stop timer" && row.value=="00:03:00" && !row.isLocked);
    m.info.active=2; m.syncTimer();
    assert(!row.isLocked && row.value=="00:03:00" && row.color==menuCard::PauseAmber);
    m.info.active=1; m.syncTimer();
    assert(row.title=="Stop timer"); // waiting for the first frame
    m.info.height=720; m.info.seconds=31; m.syncTimer();
    assert(!row.isLocked && row.title=="Timer left" && row.value=="00:02:29" && row.color==menuCard::PauseAmber);
    const auto updates=row.changes;
    for(int i=0;i<120;++i) m.syncTimer(); // paused, identical elapsed clock
    assert(row.changes==updates);
    m.info.seconds=32; m.syncTimer(); assert(row.value=="00:02:28");
    m.info.seconds=180; m.syncTimer(); assert(row.value=="00:00:00" && row.color);
    m.saveStart=true; m.syncTimer();
    assert(row.title=="Stop timer" && row.value=="00:03:00" && row.isLocked);
    m.saveStart=false; m.info.active=0; m.syncTimer(); assert(!row.isLocked);
    m.info.stopSeconds=0; m.syncTimer(); assert(row.value=="Off" && !row.color);
    m.info.active=1; m.syncTimer(); assert(row.title=="Stop timer" && row.value=="Off");
    assert(!writes && !pickWrites);
    Picker p({});
    assert(p.column==1 && p.seconds()==300 && p.picks.selected==0);
    unsigned choice=0;
    for(auto v:{600,900,1800,3600,180,180,180,300}) {
        choice=(choice+1)%8;
        now+=200;
        p.cycle(now);
        assert(p.picks.selected==choice && p.seconds()==unsigned(v) && p.progress(now)==0 && p.progress(now+195)==1);
        assert(p.progress(now+50)<.25f && p.progress(now+150)>.75f);
    }
    p.focus(2);
    p.step(-1,now); assert(p.seconds()==359);
    p.step(1,now); assert(p.seconds()==300);
    p.step(1,now); p.cycle(now); assert(p.column==1 && p.seconds()==300);
    Picker top({{3*3600+37*60+59,180,180},5});
    top.focus(0); top.step(1,now);
    assert(top.seconds()==14400 && top.fixed(1) && top.fixed(2) && !top.step(1,now));
    assert(top.picks.custom[0]==14400);
    top.focus(1); assert(top.column==0 && !top.step(1,now));
    top.focus(2); assert(top.column==0 && !top.step(1,now));
    top.step(-1,now); assert(top.seconds()==13079 && top.picks.custom[0]==13079);
    Page cap({{14400,180,180},5});
    assert(cap.picker.column==0);
    cap.tap(190,260); cap.tap(315,260);
    assert(cap.picker.seconds()==14400 && cap.picker.column==0);
    cap.key(KEY_RIGHT); cap.key(KEY_UP);
    assert(cap.picker.column==0 && cap.picker.seconds()==14400);
    cap.key(KEY_DOWN); assert(cap.picker.seconds()==10800);
    cap.key(HidNpadButton_X); assert(cap.picker.column==1 && cap.picker.seconds()==180);
    for(unsigned t=1;t<=14400;t++) {
        Picker n({{uint16_t(t),180,180},5});
        assert(n.seconds()==t);
        for(unsigned col=0;col<3;col++) {
            n.focus(col); n.step(1,now); assert(omnirec::timer::valid(n.seconds()));
            n.step(-1,now); assert(omnirec::timer::valid(n.seconds()));
        }
    }
    Page page;
    page.key(KEY_RIGHT); assert(page.picker.column==2);
    page.key(KEY_UP,KEY_UP); assert(page.picker.seconds()==301);
    now+=384; page.key(0,KEY_UP); assert(page.picker.seconds()==301);
    ++now; page.key(0,KEY_UP); assert(page.picker.seconds()==302 && page.picker.span==145);
    now+=1700; page.key(0,KEY_UP); assert(page.picker.span==60);
    ++showCount; page.key(0,KEY_UP); assert(!page.picker.held);
    page.key(KEY_LEFT); assert(page.picker.column==1);
    page.key(HidNpadButton_X); assert(page.picker.seconds()==300 && !writes);
    page.key(HidNpadButton_B); assert(back==1 && !writes);
    Page zero({{60,180,180},5}); zero.key(KEY_DOWN); zero.key(HidNpadButton_A);
    assert(zero.picker.picks.custom[0]==60);
    assert(zero.error && !writes && back==1);
    zero.key(KEY_RIGHT); zero.key(KEY_UP); assert(!zero.error);
    busy=true; zero.key(HidNpadButton_A);
    assert(!zero.error && recordingLock.pressed==now && back==1 && !writes);
    assert(!zero.picker.saveAfter && zero.readOnly);
    busy=false; zero.update(); zero.key(KEY_DOWN); zero.key(KEY_RIGHT); zero.key(KEY_UP);
    zero.key(HidNpadButton_A); assert(writes==1 && saved==1 && back==2);
    using T=tsl::elm::TouchEvent;
    Page touch;
    touch.tap(345,380);
    assert(touch.picker.seconds()==3600);
    touch.touch(T::Touch,310,155,378); touch.touch(T::Release,310,155,378);
    assert(touch.picker.seconds()==3601);
    touch.touch(T::Touch,180,222,378); touch.touch(T::Hold,180,270,378);
    touch.touch(T::Release,180,270,378); assert(touch.picker.seconds()==3661 && writes==1);
    touch.key(HidNpadButton_Y); assert(writes==2 && saved==0 && back==3);
    Page footer;
    ult::simulatedNextPage=true; footer.key(0);
    assert(writes==3 && saved==0 && back==4 && !ult::simulatedNextPage);
    // All custom slots start at 03:00 regardless of the previous selection.
    Page edit;
    for(auto seconds:edit.picker.picks.custom) assert(seconds==180);
    edit.tap(345,380); // 60-minute preset
    edit.tap(60,448);
    assert(edit.picker.picks.selected==5 && edit.picker.picks.custom[0]==180);
    unsigned old=pickWrites;
    edit.key(KEY_UP,KEY_UP);
    assert(edit.picker.picks.custom[0]==240);
    now+=385;
    edit.key(0,KEY_UP); edit.update();
    assert(pickWrites==old && edit.picker.picks.custom[0]==300);
    edit.key(0);
    now+=249; edit.update(); assert(pickWrites==old);
    now++; edit.update(); assert(pickWrites==old+1 && disk.custom[0]==300 && disk.selected==5);
    for(int i=0;i<60;++i) edit.update();
    assert(pickWrites==old+1);
    edit.tap(190,440); // All three slots are independent.
    edit.tap(310,137);
    assert(edit.picker.picks.selected==6 && edit.picker.seconds()==181);
    edit.tap(310,450);
    assert(edit.picker.picks.selected==7 && edit.picker.seconds()==180);
    edit.key(KEY_UP); edit.key(HidNpadButton_B);
    assert(pickWrites==old+2 && writes==3 && disk.selected==7);
    assert(disk.custom[0]==300 && disk.custom[1]==181 && disk.custom[2]==240);
    Page restored(disk);
    assert(restored.picker.picks.selected==7 && restored.picker.seconds()==240);
    restored.key(HidNpadButton_X);
    assert(restored.picker.picks.selected==0 && restored.picker.seconds()==300);
    restored.tap(60,440);
    assert(restored.picker.picks.selected==5 && restored.picker.seconds()==300);
    restored.tap(190,440);
    restored.key(HidNpadButton_A);
    assert(writes==4 && saved==181 && disk.selected==6);
    Page disable(disk);
    disable.key(KEY_UP); disable.key(HidNpadButton_Y);
    assert(!saved && writes==5 && disk.selected==6 && disk.custom[1]==241);
    Page fixed(disk);
    fixed.tap(180,380);
    fixed.key(HidNpadButton_B);
    assert(disk.selected==2 && Picker(disk).seconds()==900);
    Page manual(disk);
    manual.key(KEY_UP); manual.key(HidNpadButton_A);
    assert(saved==960 && disk.selected==QuickPicks::None && Picker(disk).seconds()==300);
    Page duplicate({{300,300,300},6});
    assert(duplicate.picker.seconds()==300 && duplicate.picker.picks.selected==6);
    duplicate.key(HidNpadButton_X); duplicate.key(HidNpadButton_B);
    assert(disk.selected==7 && Picker(disk).picks.selected==7);
    Page hide(disk);
    hide.key(KEY_UP);
    ult::isHidden=true; hide.update(); ult::isHidden=false;
    assert(disk.selected==7 && disk.custom[2]==360 && saved==960);
    { Page closing(disk); closing.key(KEY_UP); }
    assert(disk.custom[2]==420);
    Page retry(disk);
    retry.key(KEY_UP); writable=false;
    retry.key(HidNpadButton_A);
    assert(retry.error && disk.custom[2]==420 && saved==960);
    writable=true; retry.key(HidNpadButton_A);
    assert(disk.custom[2]==480 && saved==480);
    const auto before=requests;
    for(auto scene:{1,3,4,5,11,15}) {
        packet=scene;
        Page locked(disk,171);
        assert(locked.readOnly && locked.picker.seconds()==171 && locked.picker.picks.selected==QuickPicks::None);
        for(auto key:{KEY_UP,KEY_DOWN,HidNpadButton_X,HidNpadButton_A,HidNpadButton_Y}) {
            ++now; locked.key(key,key);
            if(scene!=5) assert(recordingLock.pressed==now);
        }
        locked.key(KEY_RIGHT); assert(locked.picker.column==2);
        locked.tap(345,380); locked.tap(60,448); locked.tap(310,155);
        locked.touch(T::Touch,180,222,378); locked.touch(T::Hold,180,270,378);
        locked.touch(T::Release,180,270,378);
        ult::simulatedNextPage=true; locked.key(0);
        assert(!locked.picker.saveAfter && locked.picker.seconds()==171);
        const auto previous=back;
        locked.key(HidNpadButton_B); assert(back==previous+1);
        Page off(disk); assert(!off.picker.seconds());
    }
    packet=0;
    Page race(disk,480);
    race.key(KEY_UP,KEY_UP);
    assert(race.picker.saveAfter);
    packet=1; now+=500;
    ult::isHidden=true; race.update(); ult::isHidden=false;
    assert(race.readOnly && !race.picker.saveAfter && !race.picker.held && race.picker.seconds()==480);
    packet=3; race.key(0,KEY_UP);
    packet=6; race.update(); race.key(0,KEY_UP);
    assert(!race.readOnly && !race.picker.saveAfter && race.picker.seconds()==480);
    { Page pending(disk); pending.key(KEY_UP); packet=1; }
    assert(requests==before);
    packet=0; race.key(KEY_UP); race.key(HidNpadButton_A);
    assert(saved==540 && disk.custom[2]==540);
}
'''
with tempfile.TemporaryDirectory() as work:
    binary=Path(work)/'timer'
    subprocess.run(['c++','-std=c++20','-I../common','-I../overlay/source','-x','c++','-','-o',binary],input=code,text=True,check=True)
    subprocess.run([binary],check=True)
print('Stop timer: idle, countdown, live, pause, resume, expiry, saving, 14400 durations, whole-hour limit, 8 buttons, 3 live slots, deduplicated writes, touch, re-entry, hide, A/B/Y, zero, errors and busy gate OK')
