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
static HidVibrationValue actual[2]{},sent[2]{};
static constexpr float mockLimit=0.4f;
static unsigned reads=0;
static bool allowed=true,rejectStop=false;
static int sends=0,individual=0;
int hidGetNpadStyleSet(int id){return id?2:0;}
int hidsysGetUniquePadsFromNpad(int,HidsysUniquePadId *ids,int,int *n){
    *n=2;ids[0]={3};ids[1]={2};return 0;
}
int hidsysGetUniquePadType(HidsysUniquePadId id,int *type){ *type=id.id;return 0; }
int hidsysSetNotificationLedPatternWithTimeout(const HidsysNotificationLedPattern *p,HidsysUniquePadId id,uint64_t ns){
    assert(id.id==2 && ns>0);packet=*p;return 0;
}
int hidIsVibrationPermitted(bool *flag){*flag=allowed;return 0;}
int hidInitializeVibrationDevices(int *h,int n,int,int){assert(n==2);h[0]=0;h[1]=1;return 0;}
int hidIsVibrationDeviceMounted(int,bool *flag){*flag=true;return 0;}
uint32_t hidGetActualVibrationValue(int h,HidVibrationValue *v){++reads; *v=actual[h];return 0;}
int hidSendVibrationValues(const int *h,const HidVibrationValue *v,int n){
    assert(n==2);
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
int main() {
    Player<Controller> p;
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
    puts("HID: 1-100% clamped motors, paired and fallback stop, busy/disabled, fade and dark tails OK");
}
