#pragma once
#include "feedback.hpp"
// Included after libnx, in the recorder and in the offline preview.
namespace omnirec::feedback {
struct Controller {
    HidsysUniquePadId lit{};
    HidVibrationDeviceHandle handles[2]{};
    unsigned count=0;
    bool hasLight=false;
    enum : unsigned { MotorAvailable=1, LightAvailable=2 };
    // Failed requests include busy motors and service errors. Track rejected
    // output commands separately so the UI can scope them to the device.
    unsigned failed=0,rejected=0;
    unsigned result() const { return failed?2|(failed<<2)|(rejected<<4):1; }
    void resetResult() { failed=rejected=0; }
    bool preview=false;

    // Slot 0 means unresolved, 1..8 are players, 9 is the handheld.
    unsigned preferred=0,loopPreferred=0;
    static HidNpadIdType id(unsigned slot) {
        return slot==9?HidNpadIdType_Handheld:static_cast<HidNpadIdType>(slot-1);
    }
    static unsigned style(unsigned slot) {
        const auto bits=hidGetNpadStyleSet(id(slot))&HidNpadStyleSet_NpadStandard;
        return bits && !(bits&(bits-1))?bits:0;
    }
    static uint64_t topology(unsigned target=0) {
        // Shared memory only. Include device bits to catch a split/merged pair.
        uint64_t result=0;
        for(unsigned slot=1;slot<=9;slot++) {
            if(target && slot!=target) continue;
            const unsigned st=style(slot);
            if(st) {
                const auto bits=hidGetNpadDeviceType(id(slot));
                result=(result*1099511628211ull)^(uint64_t(slot)<<40)^(uint64_t(st)<<32)^bits;
            }
        }
        return result;
    }
    template<class Try> static bool route(unsigned first,Try attempt) {
        auto check=[&](unsigned slot) {
            const auto st=style(slot);
            return st && attempt(id(slot),st);
        };
        if(first) return first<=9 && check(first);
        if(check(9)) return true;
        for(unsigned slot=1;slot<=8;slot++) if(check(slot)) return true;
        return false;
    }
    // Never guess between multiple controllers when no input edge was seen.
    static unsigned soleSource() {
        unsigned slot=0;
        for(unsigned i=1;i<=9;i++) if(style(i)) {
            if(slot) return 0;
            slot=i;
        }
        return slot;
    }
    static unsigned buttonsSource(uint64_t mask) {
        unsigned found=0;
        if(mask) route(0,[&](HidNpadIdType pad,unsigned) {
            PadState state{};
            padInitializeWithMask(&state,1ull<<unsigned(pad));
            padUpdate(&state);
            if((padGetButtons(&state)&mask)!=mask) return false;
            if(found) { found=0; return true; }
            found=pad==HidNpadIdType_Handheld?9:unsigned(pad)+1;
            return false;
        });
        return found;
    }
    static unsigned captureSource(unsigned hint) {
        const unsigned type=hint&255,connection=(hint>>8)&255;
        if(connection==HidNpadInterfaceType_Rail ||
           (type==HidDeviceType_DebugPad && connection==HidNpadInterfaceType_Unknown4)) return 9;
        unsigned match=0;
        if(type==HidDeviceType_FullKey3 || type==HidDeviceType_FullKey6 ||
           type==HidDeviceType_FullKey13 || type==HidDeviceType_FullKey15)
            match=HidNpadStyleTag_NpadFullKey;
        else if(type==HidDeviceType_JoyLeft2 || type==HidDeviceType_JoyLeft4)
            match=HidNpadStyleTag_NpadJoyLeft|HidNpadStyleTag_NpadJoyDual;
        if(match) {
            unsigned candidates=0,found=0;
            for(unsigned s=1;s<=8;s++) if(style(s)&match) {
                candidates|=1u<<s;
                found=s;
            }
            if(!(candidates&(candidates-1))) return found;
            // Only a completed Capture gesture with multiple matching pads
            // needs HID queries. Never guess from connection order.
            const auto indicator=hint>>16;
            if(!indicator) return 0;
            found=0;
            for(unsigned s=1;s<=8;s++) if(candidates&(1u<<s)) {
                uint8_t pattern=0;
                if(hidGetPlayerLedPattern(id(s),&pattern) || !pattern) return 0;
                if(pattern!=indicator) continue;
                if(found) return 0;
                found=s;
            }
            return found;
        }
        return soleSource();
    }
    template<class Try> static bool lightTarget(unsigned first,Try attempt,bool *uncertain=nullptr) {
        if(!first) return false;
        return route(first,[&](HidNpadIdType pad,unsigned st) {
            if(st==HidNpadStyleTag_NpadJoyLeft) return false;
            HidsysUniquePadId ids[2]{};
            s32 n=0;
            if(hidsysGetUniquePadsFromNpad(pad,ids,2,&n) || n<=0) {
                if(uncertain) *uncertain=true;
                return false;
            }
            for(int i=0;i<n && i<2;i++) {
                HidsysUniquePadType type{};
                if(hidsysGetUniquePadType(ids[i],&type)) {
                    if(uncertain) *uncertain=true;
                    continue;
                }
                if((type==HidsysUniquePadType_RightController || type==HidsysUniquePadType_FullKeyController ||
                    type==HidsysUniquePadType_Embedded) && attempt(ids[i],type)) return true;
            }
            return false;
        });
    }
    static int motors(HidNpadIdType pad,unsigned st,HidVibrationDeviceHandle *out,bool *uncertain=nullptr) {
        const int n=(st&HidNpadStyleSet_NpadFullCtrl)?2:1;
        if(hidInitializeVibrationDevices(out,n,pad,static_cast<HidNpadStyleTag>(st))) {
            if(uncertain) *uncertain=true;
            return 0;
        }
        for(int i=0;i<n;i++) {
            bool mounted=false;
            if(hidIsVibrationDeviceMounted(out[i],&mounted)) {
                if(uncertain) *uncertain=true;
                return 0;
            }
            if(!mounted) return 0;
        }
        return n;
    }
    static unsigned capabilities(unsigned slot,unsigned& uncertain,uint64_t *lightId=nullptr) {
        if(lightId) *lightId=0;
        uncertain=0;
        if(!slot || !style(slot)) return 0;
        unsigned caps=0;
        bool allowed=false,unknown=false;
        HidVibrationDeviceHandle out[2]{};
        if(hidIsVibrationPermitted(&allowed)) unknown=true;
        else if(allowed && motors(id(slot),style(slot),out,&unknown)) caps|=MotorAvailable;
        if(unknown) uncertain|=MotorAvailable;
        unknown=false;
        if(lightTarget(slot,[&](HidsysUniquePadId target,HidsysUniquePadType type) {
            if(lightId) *lightId=target.id;
            // A right Joy-Con can accept timed HOME light patterns even when
            // HID recommends a firmware update. Let the output probe decide.
            if(type==HidsysUniquePadType_RightController) return true;
            bool update=false;
            if(hidsysIsFirmwareUpdateNeededForNotification(target,&update)) {
                unknown=true;
                return false;
            }
            return !update;
        },&unknown)) caps|=LightAvailable;
        if(unknown && !(caps&LightAvailable)) uncertain|=LightAvailable;
        return caps;
    }
    static ProbeResult probeLight(HidsysUniquePadId pad) {
        // A valid, finite cycle at intensity zero. An empty pattern would
        // use the special stop path and might bypass pattern validation.
        HidsysNotificationLedPattern dark{};
        dark.baseMiniCycleDuration=1;
        dark.totalMiniCycles=1;
        dark.totalFullCycles=1;
        dark.miniCycles[0].finalStepDuration=1;
        return hidsysSetNotificationLedPatternWithTimeout(&dark,pad,25000000ull)
            ?ProbeRejected:ProbeAccepted;
    }
    void expired() { hasLight=false; }
    void clear() {
        if(!hasLight) return;
        HidsysNotificationLedPattern off{};
        hidsysSetNotificationLedPatternWithTimeout(&off,lit,100000000ull);
        expired();
    }
    bool led(Effect e,unsigned repeats) {
        const bool breathPreview=preview && repeats && e.light==Breathe;
        auto spec=pattern(e,breathPreview);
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
        // The finite hardware cycle ends in darkness. Give only the safety
        // timeout extra slack, never delay the next cue or loop handoff.
        const unsigned slack=breathPreview?(e.cadence==Normal?150:75):0;
        // Isolate the fast single-preview cutoff without changing the waveform.
        const bool fastSingle=breathPreview && e.cadence==Normal && e.speed==3 && repeats==1;
        const uint64_t ms=fastSingle?2550:(repeats?spec.ms*repeats+slack:12000);
        const bool ok=lightTarget(repeats?preferred:loopPreferred,[&](HidsysUniquePadId pad,HidsysUniquePadType) {
            if(hasLight && lit.id!=pad.id) clear();
            if(hidsysSetNotificationLedPatternWithTimeout(&p,pad,ms*1000000ull)) {
                rejected|=LightAvailable;
                return false;
            }
            lit=pad;
            hasLight=true;
            return true;
        });
        if(!ok) failed|=LightAvailable;
        return ok;
    }
    bool pulse(unsigned strength) {
        if(!startMotor(strength)) failed|=MotorAvailable;
        return count!=0;
    }
    // Split the requested amplitude equally across the 160 and 320 Hz bands.
    static constexpr float bandAmplitude(unsigned strength) { return strength*0.005f; }
    bool startMotor(unsigned strength) {
        if(!preferred) return false;
        bool allowed=false;
        if(hidIsVibrationPermitted(&allowed) || !allowed) return false;
        const float amp=bandAmplitude(strength);
        const HidVibrationValue values[2]={{amp,160,amp,320},{amp,160,amp,320}};
        route(preferred,[&](HidNpadIdType pad,unsigned st) {
            int n=motors(pad,st,handles);
            if(!n) return false;
            for(int i=0;i<n;i++) {
                HidVibrationValue v{};
                if(hidGetActualVibrationValue(handles[i],&v)) return false;
                // Do not steal a game effect or redirect it to a bystander.
                if(v.amp_low>0 || v.amp_high>0) return true;
            }
            if(hidSendVibrationValues(handles,values,n)) {
                rejected|=MotorAvailable;
                return false;
            }
            count=n;
            return true;
        });
        return count!=0;
    }
    void quiet() {
        if(!count) return;
        // HID may clamp/scale the amplitude, so comparing it with our request
        // can discard the only stop command. Stop only handles we started.
        const HidVibrationValue zero[2]={{0,160,0,320},{0,160,0,320}};
        if(hidSendVibrationValues(handles,zero,count)) {
            // A disconnected half must not leave its partner buzzing.
            for(unsigned i=0;i<count;i++)
                if(hidSendVibrationValue(handles[i],zero)) failed|=MotorAvailable;
        }
        count=0;
    }
};
}
