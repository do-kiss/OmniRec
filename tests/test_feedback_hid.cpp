// Run the actual HID adapter against a controller that clamps both amplitudes.
#include <initializer_list>
#include <cassert>
#include <cstdint>
#include <cstdio>
using s32=int32_t;
using HidNpadIdType=int;
using HidNpadStyleTag=int;
using HidVibrationDeviceHandle=int;
using HidsysUniquePadType=int;
struct HidsysUniquePadId { uint64_t id; };
struct HidVibrationValue { float amp_low,freq_low,amp_high,freq_high; };
struct Cycle { uint8_t ledIntensity,transitionSteps,finalStepDuration,pad; };
struct HidsysNotificationLedPattern {
    uint8_t baseMiniCycleDuration,totalMiniCycles,totalFullCycles,startIntensity;
    Cycle miniCycles[16];
};
enum { HidNpadIdType_No1=0,HidNpadIdType_Handheld=32,HidNpadStyleTag_NpadHandheld=2,
       HidNpadStyleSet_NpadStandard=31,HidNpadStyleSet_NpadFullCtrl=7,
       HidsysUniquePadType_RightController=2,HidsysUniquePadType_FullKeyController=1,HidsysUniquePadType_Embedded=0 };
static HidsysNotificationLedPattern packet{};
static uint64_t timeoutNs=0;
static unsigned offCommands=0;
static HidVibrationValue actual[2]{},sent[2]{};
static constexpr float mockLimit=0.4f;
static unsigned reads=0;
static bool allowed=true,rejectStop=false;
static int sends=0,individual=0;
enum { HidNpadStyleTag_NpadFullKey=1,HidNpadStyleTag_NpadJoyDual=4,HidNpadStyleTag_NpadJoyRight=16,HidNpadStyleTag_NpadJoyLeft=8,
       HidDeviceType_JoyLeft2=2,HidDeviceType_JoyLeft4=4,HidDeviceType_FullKey3=3,HidDeviceType_FullKey6=6,
       HidDeviceType_FullKey13=13,HidDeviceType_FullKey15=15,HidNpadInterfaceType_Rail=2,HidNpadInterfaceType_Unknown4=4,HidDeviceType_DebugPad=17 };
struct PadState {uint64_t mask;};
void padInitializeWithMask(PadState *pad,uint64_t mask){pad->mask=mask;}
void padUpdate(PadState*){}
static uint64_t handheldKeys=0,p1Keys=0;
uint64_t padGetButtons(PadState *pad){
    if(pad->mask==(1ull<<32)) return handheldKeys;
    if(pad->mask==1) return p1Keys;
    return pad->mask==128?1:0;
}
static int styles[33]{},motorId=-1,lightId=-1,queries=0;
static unsigned firmwareQueries=0;
static unsigned proId=1;
static bool lite=false,needsUpdate=false,probeFails=false,rejectLight=false;
int hidsysIsFirmwareUpdateNeededForNotification(HidsysUniquePadId,bool *out){
    ++firmwareQueries;
    *out=needsUpdate;return probeFails;
}
int hidGetNpadStyleSet(int id){return styles[id];}
static unsigned playerQueries=0;
static uint8_t indicators[8]={1,0,0,0,0,0,0,9};
int hidGetPlayerLedPattern(int id,uint8_t *p) {
    assert(id>=0 && id<8);
    ++playerQueries;
    *p=indicators[id];
    return *p==255;
}
unsigned hidGetNpadDeviceType(int id){return styles[id];}
int hidsysGetUniquePadsFromNpad(int pad,HidsysUniquePadId *ids,int,int *n){
    ++queries;lightId=pad;*n=2;ids[0]={3};ids[1]={pad==32?(lite?4u:2u):proId};return 0;
}
int hidsysGetUniquePadType(HidsysUniquePadId id,int *type){ *type=id.id==101?1:id.id;return 0; }
int hidsysSetNotificationLedPatternWithTimeout(const HidsysNotificationLedPattern *p,HidsysUniquePadId id,uint64_t ns){
    assert((id.id<=2 || id.id==101) && ns>0);
    if(ns==25000000ull) {
        assert(p->baseMiniCycleDuration==1 && p->totalFullCycles==1 && p->totalMiniCycles==1);
        assert(!p->startIntensity && p->miniCycles[0].finalStepDuration==1);
        for(auto c:p->miniCycles) assert(!c.ledIntensity);
    }
    if(rejectLight) return 1;
    if(!p->baseMiniCycleDuration) ++offCommands;
    packet=*p;timeoutNs=ns;return 0;
}
int hidIsVibrationPermitted(bool *flag){*flag=allowed;return 0;}
int hidInitializeVibrationDevices(int *h,int n,int id,int){motorId=id;assert(n==2 || n==1);h[0]=0;h[1]=1;return 0;}
int hidIsVibrationDeviceMounted(int,bool *flag){*flag=!lite || motorId!=32;return 0;}
uint32_t hidGetActualVibrationValue(int h,HidVibrationValue *v){++reads; *v=actual[h];return 0;}
int hidSendVibrationValues(const int *h,const HidVibrationValue *v,int n){
    assert(n==2 || n==1);
    ++sends;
    if(!v->amp_low && rejectStop) return 1;
    for(int i=0;i<n;i++) {
        auto &out=actual[h[i]];
        out=sent[h[i]]=v[i];
        if(out.amp_low>mockLimit) out.amp_low=out.amp_high=mockLimit;
    }
    return 0;
}
int hidSendVibrationValue(int h,const HidVibrationValue *v){++individual;actual[h]=*v;return 0;}
#include "feedback_hid.hpp"
using namespace omnirec::feedback;
#include "feedback_events.hpp"
using u64=uint64_t;
static u64 clockMs=100;
namespace fb=omnirec::feedback;
u64 uiTime(){return clockMs;}
static unsigned probes=0;
static bool defer=false;
static ProbeResult probeHomeLight(unsigned slot,u64 id) {
    assert((slot==1 && id==proId) || (slot==9 && id==2));
    if(defer) return ProbeDeferred;
    ++probes;
    return Controller::probeLight({id});
}
#include "../overlay/source/feedback_availability.hpp"
static void menuOwnership() {
    FeedbackAvailability parent,child;
    styles[32]=2;
    styles[0]=1;
    lite=true;
    p1Keys=1;
    rejectLight=true;
    assert(parent.refreshDevices(1,false,true) && parent.slot==1 && parent.caps==1 && probes==1);
    clockMs+=701;
    assert(!parent.refreshDevices() && probes==1);
    clockMs+=1800;
    assert(!parent.refreshDevices() && parent.caps==1 && probes==2);
    defer=true;
    rejectLight=false;
    clockMs+=10001;
    assert(!parent.refreshDevices() && parent.caps==1 && probes==2);
    defer=false;
    clockMs+=30001;
    assert(parent.refreshDevices() && parent.caps==3 && probes==3);
    clockMs+=60000;
    assert(!parent.refreshDevices() && probes==3);
    assert(child.refreshDevices() && child.slot==1 && child.caps==3);
    auto before=queries;
    for(int i=0;i<100;i++) assert(!child.refreshDevices(1));
    assert(before==queries && probes==3);
    p1Keys=0; handheldKeys=1;
    assert(child.refreshDevices(1) && child.slot==9 && !child.caps);
    assert(parent.refreshDevices() && parent.slot==9 && !parent.caps);
    p1Keys=1;
    assert(child.refreshDevices(1) && !child.slot && !child.caps);
    handheldKeys=0;
    assert(child.refreshDevices(1) && child.caps==3);
    Controller device;
    device.failed=Controller::MotorAvailable;
    child.observe(device.result());
    assert(!child.refreshDevices() && child.caps==3);
    device.failed=device.rejected=Controller::LightAvailable;
    child.observe(device.result());
    assert(child.refreshDevices() && child.caps==1);
    assert(parent.refreshDevices() && parent.caps==1);
    clockMs+=4001;
    assert(!child.refreshDevices() && child.caps==1);
    clockMs+=30000;
    assert(!child.refreshDevices() && child.caps==1);
    FeedbackAvailability reopened;
    assert(reopened.refreshDevices() && reopened.caps==1);
    rejectLight=true;
    assert(child.refreshDevices(0,true) && child.slot==9 && !child.caps);
    assert(child.refreshDevices(1) && child.slot==1 && child.caps==1);
    device.failed=device.rejected=Controller::MotorAvailable;
    child.observe(device.result());
    assert(child.refreshDevices() && !child.caps);
    clockMs+=4001;
    assert(child.refreshDevices() && child.caps==1);
    styles[0]=0;
    clockMs+=351;
    assert(child.refreshDevices() && !child.caps);
    rejectLight=false;
    styles[0]=1;
    clockMs+=351;
    assert(child.refreshDevices() && child.caps==3);
    device.failed=device.rejected=Controller::LightAvailable;
    child.observe(device.result());
    assert(child.refreshDevices() && child.caps==1);
    proId=101;
    FeedbackAvailability replacement;
    assert(replacement.refreshDevices(1,false,true) && replacement.caps==3);
    puts("Menu: handheld/P1, first key, touch, busy, rejection, retry, reconnect and cached probes OK");
}
static int references=0;
u64 armGetSystemTick(){return clockMs;}
u64 armTicksToNs(u64 ms){return ms*1000000;}
void hidsysExit(){assert(references==1);--references;}
namespace omnirec {
    bool retainLightService(){assert(!references);++references;return true;}
    u64 feedbackDeadline(u64){return 0;}
}
#include "feedback_step.hpp"
static void pauseFeedback() {
    profile=Profile{};
    notify();
    StepFeedback();
    assert(!references && !event && !mayBePlaying);
    static unsigned signals=0;
    wake.store(+[]{++signals;});
    const auto quietSends=sends,quietQueries=queries;
    owner=9;
    for(auto scene:{Start,Pause,Resume,Pause,Saved}) notify(scene);
    assert(!event && !signals && !StepFeedback() && sends==quietSends && queries==quietQueries);

    styles[32]=HidNpadStyleTag_NpadHandheld;
    styles[0]=HidNpadStyleTag_NpadFullKey;
    styles[7]=0;
    proId=1; lite=rejectLight=false;
    profile.scenes[Running]={Silent,70,Solid};
    profile.scenes[Pause]={Double,65,Twice};
    profile.scenes[Paused]={Silent,70,Breathe};
    profile.scenes[Resume]={Short,85,Single};
    profile.scenes[Saved]={Silent,70,Thrice};
    auto step=[](unsigned ms) { clockMs+=ms; return StepFeedback(); };
    notify(Start);
    assert(step(1) && lightId==32 && packet.startIntensity==10 && references==1);
    // A Pro controller pauses a recording started with attached Joy-Cons.
    owner=1;
    notify(Pause);
    assert(step(1) && lightId==0 && motorId==0 && packet.totalFullCycles==1);
    assert(packet.totalMiniCycles==4 && actual[0].amp_low>0);
    assert(step(65) && !actual[0].amp_low);
    assert(step(150) && actual[0].amp_low>0);
    assert(step(65) && !actual[0].amp_low);
    assert(step(920) && !packet.totalFullCycles && packet.miniCycles[0].transitionSteps==10);
    assert(lightId==0 && sends==quietSends+4);
    // A preview from a different controller must not change the loop owner.
    preview(profile.scenes[Resume],0,clockMs,9);
    assert(step(1) && motorId==32 && lightId==32);
    endPreview(clockMs);
    assert(step(1) && lightId==0 && owner==1 && !packet.totalFullCycles);
    assert(!actual[0].amp_low);
    // Resume supersedes the preview, even if the menu closes late.
    preview(profile.scenes[Pause],0,clockMs,1);
    assert(step(1) && motorId==0 && actual[0].amp_low>0);
    owner=9;
    notify();
    assert(!step(1) && !references && !actual[0].amp_low);
    notify(Resume);
    endPreview(clockMs);
    assert(step(1) && motorId==32 && lightId==32 && packet.totalMiniCycles==2);
    assert(step(65) && !actual[0].amp_low);
    assert(step(735) && packet.startIntensity==10 && !packet.totalFullCycles && lightId==32);
    // Overwrite queued cues before dispatch, and interrupt a live pulse on save.
    owner=1;
    notify(Pause);
    owner=9;
    notify(Resume);
    const auto before=sends;
    assert(step(1) && sends==before+1 && motorId==32 && packet.totalMiniCycles==2);
    owner=1;
    notify(Pause);
    assert(step(1) && motorId==0 && lightId==0 && actual[0].amp_low>0);
    owner=9;
    notify();
    notify(Saved);
    assert(step(1) && !actual[0].amp_low && lightId==32 && packet.totalMiniCycles==6);
    assert(!step(2000) && !references && sends==before+4);
    // A disabled pause still stops the old LED. Unknown input never falls back to P1.
    notify(Start);
    assert(step(1) && references);
    profile.scenes[Pause]=profile.scenes[Paused]=Effect{};
    notify(Pause);
    assert(!step(1) && !references);
    owner=0;
    notify(Resume);
    assert(!step(1) && !references && sends==before+4);
    notify();
    assert(!step(1) && !references && !event);
    wake.store(nullptr);
    puts("Pause/paused/resume: silent defaults, per-controller cues, loops, preemption, save and preview OK");
}
static void previewBreathing() {
    Controller device;
    device.preferred=device.loopPreferred=9;
    device.preview=true;
    for(uint8_t speed=0;speed<speeds;++speed)
        for(uint8_t peak=1;peak<=15;++peak)
            for(auto cadence:{Normal,Once,EachSecond}) {
                Effect e{0,70,Breathe,1,peak,speed,uint8_t(cadence)};
                auto original=pattern(e);
                const auto spec=pattern(e,true);
                assert(spec.ms==original.ms && spec.base==original.base);
                assert(spec.steps[0].level==peak);
                unsigned units=0;
                for(unsigned i=0;i<spec.count;i++) {
                    const auto step=spec.steps[i];
                    if(i) assert(step.level<spec.steps[i-1].level);
                    units+=step.fade+step.hold;
                }
                assert(!spec.steps[spec.count-1].level && units==(cadence==Normal?24:12));
                assert(device.led(e,1) && timeoutNs>spec.ms*1000000ull);
                const auto expectedMs=cadence!=Normal?spec.ms+75:(speed==3?2550:spec.ms+150);
                assert(timeoutNs==expectedMs*1000000ull);
            }
    const Effect fast{0,70,Breathe,1,10,3};
    assert(device.led(fast,3) && timeoutNs==5550000000ull && packet.totalFullCycles==3);
    assert(device.led(fast,0) && timeoutNs==12000000000ull && packet.totalMiniCycles==2);
    device.preview=false;
    assert(device.led(fast,1) && timeoutNs==1800000000ull && packet.totalMiniCycles==2);
    preview(fast,0,clockMs,9);
    assert(!canProbeLight());
    assert(StepFeedback() && packet.totalMiniCycles==4 && timeoutNs==2550000000ull);
    assert(!canProbeLight());
    assert(previewDeadline()==clockMs+1800);
    clockMs+=1800;
    assert(!StepFeedback() && !references && canProbeLight());
    endPreview(clockMs);
    // Check the actual HID payload and stop commands without diagnostic logs.
    const auto before=offCommands;
    auto full=fast;
    full.brightness=15;
    preview(full,0,clockMs,9);
    assert(StepFeedback() && packet.baseMiniCycleDuration==6 && packet.totalFullCycles==1);
    assert(timeoutNs==2550000000ull && previewDeadline()==clockMs+1800);
    const Cycle expected[]={{15,10,1,0},{10,3,1,0},{3,3,1,0},{0,2,3,0}};
    for(unsigned i=0;i<4;i++) {
        const auto &step=packet.miniCycles[i];
        assert(step.ledIntensity==expected[i].ledIntensity &&
               step.transitionSteps==expected[i].transitionSteps &&
               step.finalStepDuration==expected[i].finalStepDuration);
    }
    clockMs+=750;
    endPreview(clockMs);
    assert(!StepFeedback() && offCommands==before+1 && !references);
    preview(fast,0,clockMs,9);
    assert(StepFeedback());
    clockMs+=1800;
    assert(!StepFeedback() && offCommands==before+1 && !references);
    endPreview(clockMs);
    clockMs=100;
    puts("Breathing preview: all speeds, brightness, countdown, timeout and unchanged loop OK");
}
static void hotplug() {
    styles[0]=styles[7]=styles[32]=0;
    profile.scenes[Start]={Short,70,Single};
    profile.scenes[Running]={0,70,Solid};
    const auto initial=sends;
    owner.store(8);
    notify(Start);
    assert(!StepFeedback() && !references);
    styles[0]=8; // Left Joy-Con cannot light up.
    for(clockMs=500;clockMs<2000;clockMs+=100) assert(!StepFeedback() && !references);
    styles[7]=1;
    clockMs=2200;
    assert(StepFeedback() && references && lightId==7 && packet.startIntensity==10);
    styles[7]=0;
    clockMs=2700;
    assert(!StepFeedback() && !references);
    styles[32]=2;
    clockMs=3200;
    assert(!StepFeedback() && !references && sends==initial);
    styles[7]=1;
    clockMs=3600;
    assert(StepFeedback() && references && lightId==7 && sends==initial);
    styles[7]=0;
    notify();
    assert(!StepFeedback() && !references);
    preview({Short,70,Single},0,clockMs,1);
    assert(StepFeedback() && previewResult.load()==(2|(Controller::LightAvailable<<2)) && motorId==0 && lightId==7);
    clockMs+=80;
    StepFeedback();
    endPreview(clockMs);
    assert(!StepFeedback() && !references && sends==initial+2);
    styles[0]=styles[32]=0;
    preview({Short,70,Single},0,clockMs,1);
    assert(!StepFeedback() && previewResult.load()==(2|(3<<2)) && !references);
    puts("Hotplug: dormant LED, reconnect, no replay, split preview and service release OK");
}
static void joyConReconnect() {
    const unsigned queriesBefore=firmwareQueries;
    // Same pair attached, wireless, and reattached. The firmware hint never
    // masks a successful probe, even after the delayed capability refresh.
    FeedbackAvailability ui;
    lite=false; needsUpdate=true; proId=2; styles[32]=2;
    p1Keys=0; handheldKeys=1;
    assert(ui.refreshDevices(1,false,true) && ui.slot==9 && ui.caps==3);
    styles[32]=0; styles[0]=HidNpadStyleTag_NpadJoyDual;
    p1Keys=1; handheldKeys=0;
    assert(ui.refreshDevices(1) && ui.slot==1 && ui.caps==3);
    clockMs+=701;
    assert(!ui.refreshDevices() && ui.caps==3);
    styles[0]=HidNpadStyleTag_NpadJoyRight;
    rejectLight=true;
    assert(ui.refreshDevices(1) && ui.caps==1);
    rejectLight=false;
    clockMs+=2501;
    assert(ui.refreshDevices() && ui.caps==3);
    styles[0]=HidNpadStyleTag_NpadJoyLeft;
    assert(ui.refreshDevices(1) && ui.caps==1);
    styles[0]=0; styles[32]=2; handheldKeys=1; p1Keys=0;
    assert(ui.refreshDevices(1) && ui.slot==9 && ui.caps==3);
    assert(firmwareQueries==queriesBefore);
    puts("Joy-Con: handheld, wireless pair, single right/left, probe failure, retry and reattach OK");
}
int main() {
    unsigned unknown=0;
    styles[32]=2;
    Player<Controller> p;
    p.device.preferred=9;
    for(unsigned i=1;i<=100;i++) {
        rejectStop=i==100;
        p.play({Triple,uint8_t(i),Dark,1},{},1000*i);
        for(auto v:sent) {
            assert(v.freq_low==160 && v.freq_high==320);
            assert(v.amp_low==v.amp_high && v.amp_low<=0.5f);
            assert(unsigned(v.amp_low*10000+0.5f)==i*50);
        }
        for(unsigned t=1;t<=600;t++) p.tick(1000*i+t);
        assert(!p.pending() && !actual[0].amp_high && !actual[1].amp_low);
    }
    // Three pulses per strength, one preflight check per motor. No diagnostic reads.
    assert(reads==100*3*2);
    assert(sends==600 && individual==6);
    allowed=false;
    assert(!p.device.pulse(100));
    allowed=true;
    actual[0].amp_low=0.3f;
    assert(!p.device.pulse(100) && sends==600);
    for(uint8_t speed=0;speed<speeds;speed++) {
        for(uint8_t light:{Single,Twice,Thrice,Rapid,Heart,Breathe,Slow}) {
            p.device.led({0,50,light,3,14,speed},3);
            assert(packet.totalFullCycles==3);
            const auto n=packet.totalMiniCycles;
            assert(n>1 && n<16);
            const auto &last=packet.miniCycles[n-1];
            assert(!last.ledIntensity && last.finalStepDuration>=3);
            if(light==Breathe) {
                assert(n==2 && packet.miniCycles[0].ledIntensity==14);
                assert(last.transitionSteps==10 && packet.miniCycles[0].transitionSteps==10);
            }
        }
    }
    actual[0]={};rejectStop=false;
    p.device.clear();
    p={};
    styles[32]=0;
    assert(!Controller::topology() && !Controller::capabilities(0,unknown));
    const Effect light{0,70,Solid};
    p.play({},light,100);
    assert(!p.pending() && !p.loop.light);
    styles[0]=8;
    p.device.loopPreferred=1;
    assert(Controller::capabilities(1,unknown)==Controller::MotorAvailable);
    auto before=queries;
    p.play({},light,150);
    for(unsigned i=0;i<30000;i+=100) p.tick(150+i);
    assert(!p.pending() && queries==before);
    styles[0]=0; styles[32]=2; lite=true;
    assert(!Controller::capabilities(9,unknown) && !unknown);
    auto signature=Controller::topology();
    styles[7]=1;
    assert(Controller::topology()!=signature && Controller::capabilities(8,unknown)==3);
    assert(Controller::buttonsSource(1)==8);
    assert(Controller::captureSource(3)==8 && Controller::captureSource(2|(2<<8))==9);
    assert(Controller::captureSource(17|(4<<8))==9 && !Controller::captureSource(0));
    needsUpdate=true;
    assert(Controller::capabilities(8,unknown)==1 && !unknown);
    probeFails=true;
    assert(Controller::capabilities(8,unknown)==1 && unknown==2);
    needsUpdate=probeFails=false;
    allowed=false;
    assert(Controller::capabilities(8,unknown)==2 && !unknown);
    allowed=true;
    const auto prior=sends;
    preview({Short,70,Single},0,clockMs,9);
    assert(!StepFeedback() && sends==prior && !references);
    rejectLight=true;
    preview({Short,70,Single},0,clockMs,8);
    assert(StepFeedback() && motorId==7 && previewResult.load()==(2|(2<<2)|(2<<4)));
    endPreview(clockMs);
    assert(!StepFeedback() && !references);
    rejectLight=false;
    actual[0].amp_low=0.3f;
    preview({Short,70,Single},0,clockMs,8);
    assert(StepFeedback() && lightId==7 && previewResult.load()==(2|(1<<2)));
    endPreview(clockMs);
    actual[0]={};
    assert(!StepFeedback() && !references);
    Controller unresolved;
    assert(!unresolved.pulse(70) && !unresolved.led(light,1) && sends==prior+2);
    p.device.preferred=9;
    p.play({Short,70,Single},{},31000);
    assert(lightId==32 && motorId==32 && !p.buzzing && sends==prior+2);
    p.stop(31100);
    lite=false;
    styles[0]=1;
    assert(!Controller::captureSource(3) && !playerQueries);
    assert(Controller::captureSource(3|(1<<16))==1);
    assert(Controller::captureSource(3|(9<<16))==8);
    assert(!Controller::captureSource(3|(7<<16)));
    for(auto other:{1,0,255}) {
        indicators[7]=other;
        assert(!Controller::captureSource(3|(1<<16)));
    }
    indicators[7]=9;
    assert(Controller::captureSource(2|(2<<8)|(1<<16))==9);
    p.device.loopPreferred=9;
    p.device.preferred=8;
    p.play({Short,70,Single},light,32000);
    assert(lightId==7 && motorId==7);
    p.tick(33000);
    assert(lightId==32 && !p.buzzing);
    p.stop(33100);
    previewBreathing();
    hotplug();
    menuOwnership();
    joyConReconnect();
    pauseFeedback();
    puts("HID: 1-100% clamped motors, paired and fallback stop, busy/disabled, fade and dark tails OK");
}
