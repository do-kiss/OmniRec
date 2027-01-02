"""Run the controller's real menu, timing, HUD packet and acknowledgment code."""
from pathlib import Path
import tempfile, subprocess
src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
text=(src/'recording_output.cpp').read_text()
overlay=(src.parents[2]/'overlay/source/main.cpp').read_text()
heartbeat=overlay[overlay.index('static u64 saveStart='):overlay.index('#include "locale.hpp"')]
input_refresh=overlay[overlay.index('    void settleRequest()'):overlay.index('    void checkVersion()')]
settings_click=overlay.split('options->setClickListener([this](u64 b) {',1)[1].split('        });',1)[0]
def excerpt(start,end):
    return text[text.index(start):text.index(end,text.index(start))]
with tempfile.TemporaryDirectory() as d:
    test=Path(d)/'controller.cpp'
    test.write_text('''
#include <atomic>
#include <string>
#include "features.hpp"
#include "overlay_config.hpp"
#include "launcher_protocol.h"
#include <mutex>
#include <cassert>
#include "menu.hpp"
#include "countdown.hpp"
#include "feedback_events.hpp"
using u64=uint64_t;
using u32=uint32_t;
using u8=uint8_t;
namespace ams::os {
    void SignalEvent(unsigned* count) { ++*count; }
}
namespace omnirec {
void shortcutInput(bool,bool,unsigned=0);
unsigned commandWake=0;
std::mutex mutex;
struct Recorder { struct Sink { void status(const char* text){assert(!strcmp(text,"Ready"));} } sink; } rec;
u64 clockMs=100;
u64 nowMs(){return clockMs;}
'''+excerpt('constinit std::atomic<bool> background','constinit std::atomic<u32> reservedKeys')+
excerpt('constinit std::atomic<u32> reservedKeys','u64 nowMs()')+excerpt('void reserveMenu','void loadLaunchMask')+excerpt('static uint32_t cancelPacket(', 'void menuFrame()')+excerpt('shortcut::Set shortcutConfig()', 'void replayShortcutInput()')+excerpt('void pauseShortcutInput(', '\n}\n\nnamespace ams::mitm::applet')+'''
}
namespace ui {
using namespace omnirec;
u64 uiTime(){return clockMs;}
bool serviceIsActive(void*){return true;}
int server;
namespace tsl {
    namespace cfg {constexpr int FramebufferWidth=448,FramebufferHeight=720;}
    struct Color {Color(int,int,int,int){}};
}
struct Renderer {
    unsigned draws=0,scene=0,data=0,alpha=0,panels=0;
    static tsl::Color a(tsl::Color c){return c;}
    void drawRoundedRect(int,int,int,int,int,tsl::Color){++panels;}
};
namespace menuCard {
    enum class Panel { Page,Home,HomeWithStatus };
    void draw(Renderer* r,int x,int y,unsigned scene,unsigned data,int,int,unsigned alpha,Panel panel) {
        if(panel==Panel::Page) assert(x==224 && y==360);
        ++r->draws; r->scene=scene; r->data=data; r->alpha=alpha;
    }
}
#define R_FAILED(x) ((x)!=0)
#define serviceDispatchOut(s,id,value) ((value=menuPacket()),0)
#define serviceDispatch(s,id) (saveShown(),0)
'''+heartbeat+'''
constexpr unsigned HidNpadButton_A=1;
struct Settings {};
namespace tsl {
    unsigned opened=0;
    template<class Page,class... Args> void changeTo(Args...) {++opened;}
}
bool coreAbsent(){return false;}
struct Menu {
    Info info{};
    bool settingsClick(u64 b) {
'''+settings_click+'''
    }
    u64 next=0,requestUntil=0,noticeUntil=0;
    bool requestPending=false,online=true,messageError=false,starting=false;
    std::string message;
    u64 armGetSystemTick(){return clockMs;}
    const char* tr(const char* s){return s;}
    void notice(const char* s){message=s;messageError=true;noticeUntil=clockMs+2500;}
    bool query(Info& out){out.enabled=true;out.active=pending?2:active.load();out.videoFlags=suspended?128:0;return true;}
'''+input_refresh+'''
};
}
int main(){
    using namespace omnirec;
    assert(controllerState()==0);
    const feedback::Effect cue{feedback::Short,75,feedback::Single,1,7,2,feedback::EachSecond};
    feedback::preview(cue,3,clockMs);
    const auto previewStart=menuPacket();
    assert((previewStart&15)==2 && previewStart>>11==((3u<<16)|3000));
    assert(!active && !pending && !deadline.until(clockMs) && !menuCommand && !hudPacket());
    feedback::notify(feedback::Countdown);
    assert(!(menuPacket()&15));
    menuUntil=0; menuWatching=false;
    recordedLayers=0;
    active=true;
    assert(!wantsMenuFrame() && !(menuPacket()>>31) && !videoBadge());
    recordedLayers=layerBit(VideoLayer::Badge);
    current=Default|256; firstFrameMs=50;
    assert(videoBadge() && !dotWanted && !wantsMenuFrame());
    current=withTransparency(current,100); assert(!videoBadge());
    // A hidden capsule must not hide or reset the independent menu clock.
    assert((menuPacket()&15)==1);
    frozenMs=12345; suspended=true;
    const auto hiddenPause=menuPacket();
    assert((hiddenPause&15)==3 && (hiddenPause>>11)==12);
    clockMs+=90000;
    suspended=false; // waiting for the resumed keyframe
    assert(menuPacket()==hiddenPause);
    firstFrameMs=clockMs-frozenMs; frozenMs=0;
    clockMs+=1000;
    const auto hiddenLive=menuPacket();
    assert((hiddenLive&15)==1 && (hiddenLive>>11)==13);
    menuAction(3);
    assert(!hudPacket() && !dotWanted);
    clockMs=100;
    current=Default; firstFrameMs=0;
    recordedLayers=DefaultLayers;
    ui::menuHeartbeat(true);
    assert(ui::sendMenuPixels && !ui::saveStart && !hudPacket());
    assert((ui::packet&15)==4); // no recording badge before the first frame
    feedback::notify(feedback::Start);
    feedback::preview(cue,5,clockMs);
    ui::packetTick=0;
    ui::menuHeartbeat();
    assert(ui::sendMenuPixels && (ui::packet&15)==2 && (ui::packet>>11)==((5u<<16)|5000));
    ui::Renderer pageFrame;
    assert(!ui::drawPageAnimation(&pageFrame) && !pageFrame.draws); // Y has a separate preview ring.
    feedback::notify();
    assert(!feedback::previewRing(clockMs));
    active=false;
    ui::packetTick=0; menuUntil=0; menuWatching=false;
    ui::menuHeartbeat(true);
    assert(!ui::sendMenuPixels);
    ui::packetTick=0; menuUntil=0; menuWatching=false;
    menuAction(1);
    assert(!menuCommand);
    background=true;
    menuAction(1);
    assert(menuCommand.exchange(0)==1 && menuUntil==450);
    assert(controllerState()==1 && !hudPacket());
    pending=true;
    deadline.start(clockMs+3000);
    assert(!countdownReady(clockMs) && deadline.until(clockMs)==3100);
    clockMs=450;
    const auto frame=menuPacket();
    assert(menuVisible(clockMs) && (frame&15)==13 && ((frame>>11)&8191)==2650);
    feedback::preview(cue,5,clockMs);
    assert(menuPacket()==frame);
    feedback::endPreview(clockMs);
    session=Session::Suppressed;
    menuAction(3);
    assert(!menuVisible(clockMs) && session==Session::Cold);
    assert((hudPacket()&0xffffffffu)==frame && deadline.until(clockMs)==3100);
    assert(!countdownReady(clockMs) && deadline.until(clockMs)==3100);
    menuAction(2);
    assert(!menuCommand && pending);
    for(unsigned n=0;n<3;n++){
        if(!n) assert(controllerState()==2 && (hudPacket()&15)==13);
        reserveMenu(clockMs+1200);
        assert(!countdownReady(clockMs) && deadline.until(clockMs)==3100);
        assert(controllerState()==1 && !hudPacket() && (menuPacket()&15)==13-n);
        clockMs+=1000;
    }
    assert(menuVisible(clockMs) && countdownReady(clockMs));
    pending=false;
    deadline.start(0);
    active=true;
    clockMs+=250;
    assert(controllerState()==2 && (hudPacket()&15)==4);
    clockMs+=1500;
    assert(controllerState()==2 && (hudPacket()&15)==4);
    current=Default|256;
    assert(controllerState()==1 && !hudPacket());
    current=Default;
    dotWanted=true;
    hudLanguage=13;
    assert((hudPacket()&15)==1 && (hudPacket()>>56)==13);
    auto bindings=shortcut::Set{};
    bindings.action[1]={2,shortcut::Long,2,2};
    shortcutBits=bindings.pack();
    feedback::owner=3;
    pauseShortcutInput(9);
    assert(!menuCommand.load() && !commandWake && feedback::owner==3);
    firstFrameMs=1;
    assert(shortcutConfig().action[1].key==2 && shortcutConfig().action[1].enabled());
    reservedKeys=1<<2;
    assert(!shortcutConfig().action[1].enabled());
    reservedKeys=0;
    // UI and shortcut share one command. Duplicates must not wake twice.
    pauseShortcutInput(9);
    menuAction(PauseRecording|(1<<8));
    assert(commandWake==1 && menuCommand.exchange(0)==(7|(9<<8)) && feedback::owner==3);
    suspended=true; frozenMs=12345;
    const auto pausePacket=hudPacket();
    // Hot-updated core with an older resident HUD, then a native HUD.
    assert((pausePacket&15)==1 && (uint32_t(pausePacket)>>11)==12);
    assert((omniHudDecode(pausePacket)&15)==3 && omniHudDecode(pausePacket)>>11==12);
    assert((pausePacket>>56)==13 && ((pausePacket>>32)&7)==position(current.load()));
    assert((menuPacket()&15)==3 && !hudPacket());
    menuAction(3);
    assert(controllerState()==2 && hudPacket()==pausePacket);
    assert(recordingOpen() && !captureRunning());
    assert(!videoBadge() && !wantsMenuFrame());
    clockMs+=90000;
    assert(hudPacket()==pausePacket);
    menuAction(ResumeRecording|(1<<8));
    pauseShortcutInput(9);
    assert(commandWake==2 && menuCommand.exchange(0)==(8|(1<<8)) && feedback::owner==3);
    suspended=false;
    assert(hudPacket()==pausePacket); // still waiting for the IDR
    frozenMs=0;
    assert((omniHudDecode(hudPacket())&15)==1 && !(hudPacket()&OMNI_HUD_PAUSED));
    menuAction(2|(9<<8));
    menuAction(7|(1<<8));
    assert(commandWake==2 && menuCommand.exchange(0)==(2|(9<<8)) && controllerState()==1 && !hudPacket());
    assert(feedback::owner==3);
    shortcutInput(true,false);shortcutInput(true,true,5);shortcutInput(false,false);
    assert(keyRequest.exchange(0)==(1|(5<<8)) && feedback::owner==3);
    active=dotWanted=false;
    finishScene=5;
    stopUntil=clockMs+5400;
    assert((menuPacket()&15)==5);
    assert(controllerState()==1 && !hudPacket());
    // B closes the overlay before the file finishes, with no command 29.
    clockMs+=500;
    assert(!menuVisible(clockMs) && controllerState()==1 && !hudPacket());
    finishScene=6;
    assert(controllerState()==1 && !hudPacket());
    dotClosed();
    assert(!dotLive && controllerState()==1 && (menuPacket()&15)==6);
    // B during the check mark must not replay the card either.
    clockMs+=500;
    assert(!menuVisible(clockMs) && controllerState()==1 && !hudPacket());
    menuSave=false; // the next recording is stopped by its shortcut
    assert(controllerState()==2 && (hudPacket()&15)==6);
    const auto redSave=hudPacket();
    finishPaused=true;
    assert(hudPacket()==(redSave|OMNI_HUD_PAUSED) && omniHudDecode(hudPacket())==uint32_t(redSave));
    finishPaused=false;
    assert(hudPacket()==redSave);
    saveShown();
    dotClosed();
    assert(!stopUntil && controllerState()==1);
    // Drive the actual overlay heartbeat with a shortcut stop. Exercise fast
    // completion, a long flush, error/no frames and exiting during the spinner.
    for(unsigned result:{6u,7u,8u,5u}) {
        clockMs+=500;
        menuSave=false;
        active=true;
        dotWanted=true;
        ui::menuHeartbeat();
        assert(!ui::saveStart);
        active=dotWanted=false;
        finalSeconds=123;
        finishStyle=0x80000000u|(20<<4);
        finishScene=result==7?5:result;
        stopUntil=clockMs+5400;
        clockMs+=125;
        ui::menuHeartbeat();
        assert(menuSave && ui::saveStart==clockMs && !ui::confirmed);
        pageFrame={};
        assert(ui::drawPageAnimation(&pageFrame) && pageFrame.panels==1 && pageFrame.draws==1);
        assert(pageFrame.scene==5 && pageFrame.data==123 && pageFrame.alpha==20);
        assert(((ui::packet>>11)&0xfffff)==123 && !(menuPacket()>>31));
        const u64 began=clockMs;
        clockMs+=825;
        ui::menuHeartbeat();
        assert(ui::saveStart==began && !ui::confirmed);
        if(result==5) {
            menuAction(3);
            clockMs+=500;
            finishScene=6;
            assert(controllerState()==1 && !hudPacket() && !(menuPacket()>>31));
            saveShown();
            clockMs+=2100;
            ui::menuHeartbeat();
            break;
        }
        if(result==7) {
            clockMs+=2000;
            ui::menuHeartbeat();
            assert(!ui::confirmed && ui::saveStart==began);
            finishScene=result;
        }
        clockMs+=25;
        ui::menuHeartbeat();
        assert(ui::confirmed==clockMs && (ui::packet&15)==result);
        clockMs+=1800;
        ui::menuHeartbeat();
        assert(!stopUntil && !ui::saveStart && !hudPacket());
        menuAction(3);
    }
    // Rapid retries must never extend a pending command or a completed save.
    ui::Menu page;
    page.requestPending=true;
    page.requestUntil=clockMs+750;
    for(int i=0;i<15;++i) {
        assert(!page.refreshForInput());
        clockMs+=50;
    }
    assert(page.noticeUntil>clockMs && page.refreshForInput() && page.message.empty());
    ui::saveStart=clockMs;
    finishScene=5;
    stopUntil=clockMs+5400;
    for(int i=0;i<10;++i) {
        assert(!page.refreshForInput());
        clockMs+=25;
    }
    finishScene=6;
    assert(page.refreshForInput() && !ui::saveStart && !stopUntil && page.message.empty());
    pending=true;
    assert(page.settingsClick(1) && page.info.active==2 && ui::tsl::opened==1);
    pending=false;
    active=true;
    assert(page.settingsClick(1) && page.info.active==1 && ui::tsl::opened==2);
    suspended=true;
    assert(page.settingsClick(1) && paused(page.info) && ui::tsl::opened==3);
    active=suspended=false;
    assert(page.settingsClick(1) && !page.info.active && ui::tsl::opened==4);
    menuSave=false; // recording start resets ownership
    menuAction(1);
    clockMs+=2001;
    assert(!menuVisible(clockMs)); // timeout if the overlay dies
    for(unsigned seconds=0;seconds<=5;seconds++){
        settings=withCountdown(Default,seconds);
        deadline.start(0);
        pending=true;
        reserveMenu(clockMs+9000);
        const auto target=clockMs+seconds*1000;
        deadline.start(target);
        countAlpha=seconds*20;
        ui::packetTick=0;
        for(;clockMs<target;clockMs+=25){
            assert(!countdownReady(clockMs) && deadline.until(clockMs)==target);
            const auto p=menuPacket();
            assert((p&15)==11+(target-clockMs-1)/1000);
            assert(((p>>11)&8191)==target-clockMs);
            assert((p>>24)==seconds);
            ui::menuHeartbeat();
            pageFrame={};
            assert(ui::drawPageAnimation(&pageFrame) && pageFrame.draws==1 && !pageFrame.panels);
            assert(pageFrame.scene==(p&15) && pageFrame.alpha==countAlpha);
            assert(pageFrame.data==((seconds<<16)|(target-clockMs)));
            ui::Renderer home;
            assert(ui::drawCountdown(&home,180,85,ui::menuCard::Panel::Home));
            assert(home.data==pageFrame.data && home.alpha==pageFrame.alpha && home.scene==pageFrame.scene);
            menuAction(2);
            assert(pending && deadline.until(clockMs)==target);
        }
        assert(menuVisible(clockMs) && countdownReady(clockMs));
        ui::menuHeartbeat();
        pageFrame={};
        assert(!ui::drawPageAnimation(&pageFrame) && !pageFrame.draws);
        pending=false;
    }
    countAlpha=37;
    menuCommand=0;
    auto begin=[&](unsigned remaining) {
        pending=true;active=false;keyRequest=false;
        deadline.start(clockMs+remaining);
    };
    auto left=[&](){return (menuPacket()>>11)&8191;};
    auto cancelled=[&](){
        assert(!pending && !deadline.until(clockMs) && !active && !menuCommand && !stopUntil);
        const auto packet=menuPacket();
        assert((packet&15)==10 && (packet>>24)==0 && ((packet>>4)&127)==countAlpha);
        ui::menuHeartbeat();
        pageFrame={};
        assert(ui::drawPageAnimation(&pageFrame) && !pageFrame.panels && pageFrame.draws==1);
        assert(pageFrame.scene==10 && pageFrame.data==(packet>>11) && pageFrame.alpha==countAlpha);
        clockMs+=320;
        menuAction(3);
        assert(controllerState()==2 && (hudPacket()&15)==10 && ((hudPacket()>>24)&255)==64);
        clockMs+=380;
        const auto still=menuPacket();
        assert((still>>24)==140);
        clockMs+=625;
        assert(menuPacket()==still);
        clockMs+=540;
        assert((menuPacket()>>24)==248 && !hudPacket());
        clockMs+=10;
        assert(!menuPacket());
    };
    begin(1000);menuAction(5);
    clockMs+=499;menuAction(6);
    assert(left()==501);
    begin(600);menuAction(5);
    clockMs+=500;assert(left()==100);
    clockMs+=220;assert(left()==100 && !countdownReady(clockMs));
    menuAction(6);
    clockMs+=99;assert(left()==1);
    ++clockMs;assert(countdownReady(clockMs));
    for(unsigned remaining:{500u,501u,600u,1000u,5000u}) {
        begin(remaining);
        menuAction(5);
        clockMs+=799;
        assert(!countdownReady(clockMs) && left()==(remaining==500?1:remaining-500));
        ++clockMs;menuAction(4);cancelled();
    }
    // Leaving the menu releases its button. A shortcut remains independent.
    begin(1200);menuAction(5);clockMs+=710;menuAction(3);
    assert(((hudPacket()>>11)&8191)==700);
    clockMs+=100;assert(left()==600);
    for(unsigned trigger=500;trigger<=3000;trigger+=500) {
        begin(650);
        shortcutInput(true,false);
        clockMs+=trigger;
        assert(!countdownReady(clockMs) && left()==150);
        shortcutInput(true,true,9);cancelled();shortcutInput(false,false);
        assert(feedback::owner==9);
    }
    begin(800);shortcutInput(true,false);clockMs+=900;
    assert(left()==300);menuAction(3);
    clockMs+=200;assert(controllerState()==2 && ((hudPacket()>>11)&8191)==300);
    shortcutInput(false,false);clockMs+=175;assert(left()==125);
    begin(2000);shortcutInput(true,false);clockMs+=710;
    assert(left()==1500);menuAction(5);assert(left()==1500);
    clockMs+=530;shortcutInput(false,false);assert(left()==1500);
    clockMs+=80;menuAction(6);clockMs+=10;assert(left()==1490);
    begin(1000);menuAction(5);clockMs+=1300;assert(!countdownReady(clockMs));
    clockMs+=500;assert(countdownReady(clockMs)); // dead OVL
    begin(499);shortcutInput(true,false);clockMs+=499;
    assert(countdownReady(clockMs));
    pending=false;active=true;
    clockMs+=1001;shortcutInput(true,true);shortcutInput(false,false);
    menuAction(4);
    assert(active && !keyRequest && !menuCommand && !menuSave);
    background=false;
    assert(controllerState()==0);
}
''')
    exe=Path(d)/'controller'
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',src,'-I',src.parents[2]/'overlay/source',test,'-o',exe],check=True)
    subprocess.run([exe],check=True)
print('Subpage countdown, cancellation, transparency, 500 ms pause, A and shortcut resume/cancel, overlap, expiry, late holds, HUD handoff, capsule, saving, retry, success acknowledgment and exit OK')
