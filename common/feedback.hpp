#pragma once
#include <cstdint>

namespace omnirec::feedback {
enum Scene : unsigned { Start, Running, Saved, Cancel, Failed, Countdown, Pause, Paused, Resume, Count };
constexpr bool isLoop(unsigned scene) { return scene==Running || scene==Paused; }
enum Cadence : uint8_t { Normal, Once, EachSecond };
enum Motor : uint8_t { Silent, Short, Long, Double, Triple };
enum Light : uint8_t { Dark, Single, Twice, Thrice, Breathe, Heart, Rapid, Solid, Slow };
// The controller uses 12.5 ms ticks. These rates are relative to 8 ticks.
inline constexpr uint8_t ticks[]={12,10,8,6,4};
inline constexpr unsigned speeds=sizeof ticks/sizeof *ticks;
struct Effect {
    uint8_t motor=Silent, strength=70, light=Dark, repeats=1, brightness=10, speed=2, cadence=Normal;
    constexpr bool enabled() const { return motor || light; }
    constexpr bool valid(unsigned scene) const {
        if(brightness<1 || brightness>15 || speed>=speeds) return false;
        if(scene>=Count || motor>Triple || strength<1 || strength>100 || repeats<1 || repeats>5) return false;
        if(scene==Countdown) return (cadence==Once || cadence==EachSecond) && repeats==1 && light<=Heart;
        if(cadence!=Normal) return false;
        if(isLoop(scene)) return !motor && repeats==1 &&
            (light==Dark || light==Solid || light==Breathe || light==Slow || light==Heart);
        return light<=Heart || (scene==Failed && light==Rapid);
    }
    constexpr uint32_t pack() const {
        return motor | (strength<<4) | (light<<12) | (repeats<<16) | (brightness<<19) | (speed<<23) | (cadence<<26);
    }
    static constexpr Effect unpack(uint32_t x) {
        return {uint8_t(x&15),uint8_t(x>>4),uint8_t((x>>12)&15),uint8_t((x>>16)&7),
                uint8_t((x>>19)&15),uint8_t((x>>23)&7),uint8_t((x>>26)&3)};
    }
};
struct Profile {
    // Initialize the countdown in place. On devkitA64 16.1, assigning its
    // cadence after implicit array initialization lost the other defaults.
    static_assert(Countdown==5 && Count==9);
    Effect scenes[Count]{{},{},{},{},{},Effect{.cadence=Once},{},{},{}};
};
enum class Mode : uint8_t { Default, Custom, Off };
constexpr Mode nextMode(Mode m) {
    return m==Mode::Default?Mode::Custom:m==Mode::Custom?Mode::Off:Mode::Default;
}
// Scene order matches the INI. The UI and INI use speeds 1..5, the
// controller indexes ticks[] from zero.
inline constexpr Profile Preset{{
    {Long,   50,Single, 1,10,1},
    {Silent, 70,Breathe,1, 8,2},
    {Triple, 70,Thrice, 1,10,4},
    {Short,  50,Single, 1,10,1},
    {Triple, 70,Rapid,  1,10,4},
    {Double, 50,Heart,  1,10,3,EachSecond},
    {Double, 50,Twice,  1,10,4},
    {Silent, 70,Slow,   1,10,2},
    {Double, 70,Twice,  1,10,4}
}};
constexpr Profile effective(Mode mode,const Profile& custom) {
    return mode==Mode::Default?Preset:mode==Mode::Custom?custom:Profile{};
}
constexpr uint64_t ModeCommand=0xe500000000000000ull;
constexpr unsigned ModeLocked=6;
constexpr uint64_t modeRequest(Mode mode) { return ModeCommand|uint8_t(mode); }
constexpr bool isModeRequest(uint64_t request) {
    return request>=ModeCommand && request<=modeRequest(Mode::Off);
}
constexpr uint64_t ProbeLight=0xe400000000000000ull;
// Use distinct replies so an older core's generic IPC error is never a rejection.
enum ProbeResult : unsigned { ProbeDeferred=0x50, ProbeAccepted, ProbeRejected };
constexpr uint64_t PreviewStatus=0xe300000000000000ull;
constexpr uint64_t Preview=0xe100000000000000ull, EndPreview=0xe200000000000000ull;
constexpr uint64_t Command=0xe000000000000000ull;
constexpr uint64_t request(unsigned scene,Effect e,uint64_t command=Command) { return command|(uint64_t(scene)<<32)|e.pack(); }
constexpr bool decode(uint64_t x,unsigned& scene,Effect& e,uint64_t command=Command) {
    scene=(x>>32)&255;
    e=Effect::unpack(uint32_t(x));
    return e.valid(scene) && x==request(scene,e,command);
}
// Use the same hardware timing for preview, playback and the handoff to the loop.
struct Step { uint8_t level, fade, hold; };
struct Pattern {
    Step steps[10]{};
    unsigned count=0,ms=0,base=8;
    constexpr void add(uint8_t level,uint8_t fade,uint8_t hold) {
        steps[count++]={level,fade,hold};
        ms+=(base*25/2)*(fade+hold);
    }
};
constexpr Pattern pattern(Effect e,bool preview=false) {
    Pattern p;
    const auto light=e.light,peak=e.brightness;
    // Countdown cues fit inside a digit even at the slowest rate. Sum all
    // ticks before converting half-millisecond hardware intervals to ms.
    if(e.cadence!=Normal) {
        p.base=ticks[e.speed]/2;
        if(light==Breathe) {
            p.add(peak,4,1);
            if(preview && peak>=2) { p.add(peak/2,2,1); p.add(0,1,3); }
            else p.add(0,4,3);
        }
        else if(light==Heart) { p.add(peak,0,2); p.add(0,0,1); p.add((peak+1)/2,0,2); p.add(0,0,7); }
        else if(light>=Single && light<=Thrice) {
            for(unsigned i=0;i<light;i++) { p.add(peak,0,1); p.add(0,0,i+1==light?5:1); }
        }
        unsigned units=0;
        for(unsigned i=0;i<p.count;i++) units+=p.steps[i].fade+p.steps[i].hold;
        p.ms=units*p.base*25/2;
        return p;
    }
    if(light!=Solid) p.base=ticks[e.speed];
    if(light==Breathe) {
        // Symmetric ramps and a short dark tail. Keep the 24-tick period.
        p.add(peak,10,1);
        // A finite preview reaches a low level before the final fade to
        // zero. Intermediate holds are part of the same ten falling ticks.
        if(preview && peak>=3) {
            p.add((peak*2+1)/3,3,1);
            p.add((peak+2)/5,3,1);
            p.add(0,2,3);
        } else if(preview && peak==2) {
            p.add(1,4,1); p.add(0,5,3);
        } else p.add(0,10,3);
    }
    else if(light==Heart) { p.add(peak,0,2); p.add(0,0,1); p.add((peak+1)/2,0,2); p.add(0,0,7); }
    else if(light==Solid) { p.add(peak,0,12); p.add(peak,0,12); }
    else if(light==Slow) { p.add(peak,0,2); p.add(0,0,10); }
    else if(light==Rapid) for(unsigned i=0;i<5;i++) {p.add(peak,0,1);p.add(0,0,1);}
    else if(light>=Single && light<=Thrice)
        for(unsigned i=0;i<light;i++) {p.add(peak,1,1);p.add(0,1,1);}
    // Separate groups of flashes, without slowing the flashes inside a group.
    if(light==Rapid || (light>=Single && light<=Thrice)) {
        p.steps[p.count-1].hold+=4;
        p.ms+=4*(p.base*25/2);
    }
    return p;
}
constexpr unsigned pulses(unsigned motor) { return motor==Triple?3:motor==Double?2:motor?1:0; }
constexpr unsigned width(unsigned motor) { return motor==Long?220:65; }
inline constexpr unsigned PulseGapMs=150, GroupGapMs=350;
constexpr unsigned duration(Effect e) {
    auto n=pulses(e.motor);
    auto a=n?n*width(e.motor)+(n-1)*PulseGapMs:0;
    auto b=pattern(e).ms*e.repeats;
    return a>b?a:b;
}
// A new event supersedes pending pulses and unconditionally cancels its predecessor.
template<class Device> struct Player {
    Device device{};
    uint64_t motorDue=0,lightDue=0,restUntil=0;
    uint8_t remaining=0;
    bool buzzing=false;
    Effect current{},loop{};
    bool pending() const { return motorDue || lightDue; }
    void stop(uint64_t now) {
        if(buzzing) { device.quiet(); restUntil=now+GroupGapMs; }
        if(lightDue) device.clear();
        motorDue=lightDue=0;
        buzzing=false;
        loop={}; remaining=0;
    }
    void renew(uint64_t now) {
        if(!device.led(loop,0)) { loop={}; return; }
        const unsigned ms=pattern(loop).ms;
        // Renew near 9.6 s at a whole-cycle boundary before the 12 s timeout.
        lightDue=now+((9600+ms/2)/ms)*ms;
    }
    void tick(uint64_t now) {
        if(lightDue && now>=lightDue) {
            lightDue=0;
            device.expired();
        }
        if(motorDue && now>=motorDue) {
            motorDue=0;
            if(buzzing) {
                device.quiet();
                buzzing=false;
                restUntil=now+GroupGapMs;
                if(remaining) motorDue=now+PulseGapMs;
            } else if(remaining && device.pulse(current.strength)) {
                --remaining;
                buzzing=true;
                motorDue=now+width(current.motor);
            }
        }
        // A short flash can finish before the last pulse. Wait for both.
        if(loop.light && !lightDue && !motorDue) renew(now);
    }
    void play(Effect e,Effect follow,uint64_t now) {
        stop(now);
        current=e;
        loop=follow;
        if(e.light && device.led(e,e.repeats)) {
            lightDue=now+pattern(e).ms*e.repeats;
        }
        remaining=pulses(e.motor);
        if(remaining) motorDue=restUntil>now?restUntil:(now?now:1);
        tick(now);
    }
};

// Both the menu preview and actual countdown use an absolute end time.
// Re-evaluate the digit after a pause or late wake instead of replaying missed ticks.
template<class Device> struct Timeline : Player<Device> {
    Effect cue{},resume{};
    uint64_t previewEnd=0;
    unsigned digit=0,total=0;
    bool pending() const { return digit || Player<Device>::pending(); }
    void reset(uint64_t now) {
        this->stop(now);
        this->restUntil=0;
        digit=total=0;
        previewEnd=0;
        resume={};
    }
    void begin(Effect e,Effect loop,uint64_t now,uint64_t end=0,bool preview=false) {
        reset(now);
        if(e.cadence==Normal) { this->play(e,loop,now); return; }
        if(!e.enabled() || end<=now) return;
        if(e.cadence==Once && !preview) {
            // No digit wake-ups are needed after the first real pulse.
            this->play(e,{},now);
            return;
        }
        cue=e;
        if(preview) { previewEnd=end; resume=loop; }
        digit=total=unsigned((end-now+999)/1000);
        this->play(cue,{},now);
    }
    unsigned advance(uint64_t now,uint64_t actualEnd) {
        unsigned wait=100;
        if(digit) {
            const auto end=previewEnd?previewEnd:actualEnd;
            if(now>=end) {
                const auto follow=resume;
                reset(now);
                if(follow.light) this->play({},follow,now);
                return wait;
            }
            const auto left=end-now;
            const auto current=unsigned((left+999)/1000);
            if(current<digit) {
                digit=current;
                if(cue.cadence==EachSecond) {
                    this->stop(now);
                    this->restUntil=0;
                    this->play(cue,{},now);
                }
            }
            const auto next=unsigned((left-1)%1000)+1;
            if(next<wait) wait=next;
        }
        this->tick(now);
        if(this->motorDue>now && this->motorDue-now<wait) wait=unsigned(this->motorDue-now);
        return wait;
    }
};
}
