#pragma once
#include "feedback.hpp"
// Included after libnx, in the recorder and in the offline preview.
namespace omnirec::feedback {
struct Controller {
    HidsysUniquePadId lit{};
    HidVibrationDeviceHandle handles[2]{};
    unsigned count=0;
    bool hasLight=false;
    bool unavailable=false;

    static HidNpadIdType target() {
        return (hidGetNpadStyleSet(HidNpadIdType_Handheld)&HidNpadStyleTag_NpadHandheld)?
                HidNpadIdType_Handheld:HidNpadIdType_No1;
    }
    void expired() { hasLight=false; }
    void clear() {
        if(!hasLight) return;
        HidsysNotificationLedPattern off{};
        hidsysSetNotificationLedPatternWithTimeout(&off,lit,100000000ull);
        expired();
    }
    void led(Effect e,unsigned repeats) {
        auto spec=pattern(e);
        HidsysNotificationLedPattern p{};
        p.baseMiniCycleDuration=spec.base;
        // Include the final fade/hold, as in switch-examples/notification-led.
        // The spare terminal entry is dark except for a steady light.
        p.totalMiniCycles=spec.count;
        if(e.light==Solid) p.miniCycles[spec.count].ledIntensity=e.brightness;
        p.totalFullCycles=repeats;
        if(e.light==Solid) p.startIntensity=e.brightness;
        for(unsigned i=0;i<spec.count;i++) {
            const auto step=spec.steps[i];
            p.miniCycles[i]={step.level,step.fade,step.hold,0};
        }
        HidsysUniquePadId ids[2]{};
        s32 n=0;
        if(!hidsysGetUniquePadsFromNpad(target(),ids,2,&n)) {
            for(int i=0;i<n && i<2;i++) {
                HidsysUniquePadType type{};
                if(hidsysGetUniquePadType(ids[i],&type) ||
                   (type!=HidsysUniquePadType_RightController && type!=HidsysUniquePadType_FullKeyController &&
                    type!=HidsysUniquePadType_Embedded)) continue;
                if(hasLight && lit.id!=ids[i].id) clear();
                // Bound even looping effects if the module disappears.
                const uint64_t ms=repeats?spec.ms*repeats:12000;
                if(!hidsysSetNotificationLedPatternWithTimeout(&p,ids[i],ms*1000000ull)) {
                    lit=ids[i];
                    hasLight=true;
                    return;
                }
            }
        }
        unavailable=true;
    }
    bool pulse(unsigned strength) {
        unavailable|=!startMotor(strength);
        return count!=0;
    }
    // Split the requested amplitude equally across the 160 and 320 Hz bands.
    static constexpr float bandAmplitude(unsigned strength) { return strength*0.005f; }
    bool startMotor(unsigned strength) {
        bool allowed=false;
        if(hidIsVibrationPermitted(&allowed) || !allowed) return false;
        const auto id=target();
        const unsigned style=hidGetNpadStyleSet(id)&HidNpadStyleSet_NpadStandard;
        if(!style || (style&(style-1))) return false;
        const int n=(style&HidNpadStyleSet_NpadFullCtrl)?2:1;
        if(hidInitializeVibrationDevices(handles,n,id,static_cast<HidNpadStyleTag>(style))) return false;
        for(int i=0;i<n;i++) {
            HidVibrationValue v{};
            bool mounted=false;
            if(hidIsVibrationDeviceMounted(handles[i],&mounted) || !mounted ||
               hidGetActualVibrationValue(handles[i],&v) || v.amp_low>0 || v.amp_high>0) return false;
        }
        const float amp=bandAmplitude(strength);
        const HidVibrationValue values[2]={{amp,160,amp,320},{amp,160,amp,320}};
        if(hidSendVibrationValues(handles,values,n)) return false;
        count=n;
        return true;
    }
    void quiet() {
        if(!count) return;
        // HID may clamp/scale the amplitude, so comparing it with our request
        // can discard the only stop command. Stop only handles we started.
        const HidVibrationValue zero[2]={{0,160,0,320},{0,160,0,320}};
        if(hidSendVibrationValues(handles,zero,count)) {
            // A disconnected half must not leave its partner buzzing.
            for(unsigned i=0;i<count;i++)
                if(hidSendVibrationValue(handles[i],zero)) unavailable=true;
        }
        count=0;
    }
};
}
