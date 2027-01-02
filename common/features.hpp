#pragma once
#include <cstdint>
#include "filenames.hpp"
#include "shortcuts.hpp"

namespace omnirec {
constexpr uint32_t DefaultCountdownAlpha=20,DefaultCapsuleAlpha=35;
constexpr unsigned modeOf(uint32_t raw) { return ((raw>>4)&7)|((raw>>6)&24); }
constexpr uint32_t withMode(uint32_t raw,unsigned mode) {
    return (raw&~0x670u)|((mode&7)<<4)|((mode&24)<<6);
}
constexpr unsigned countdown(uint32_t raw) { return (raw>>11)&7; }
constexpr uint32_t withCountdown(uint32_t raw,unsigned seconds) {
    return (raw&~0x3800u)|(seconds<<11);
}
constexpr unsigned transparency(uint32_t raw) { return (raw>>14)&127; }
constexpr uint32_t withTransparency(uint32_t raw,unsigned percent) {
    return (raw&~(127u<<14))|(percent<<14);
}
constexpr unsigned position(uint32_t raw) { return (raw>>21)&7; }
constexpr uint32_t withPosition(uint32_t raw,unsigned slot) {
    return (raw&~(7u<<21))|(slot<<21);
}
constexpr unsigned holdStep(uint32_t raw) { return (raw>>28)&7u; }
constexpr unsigned holdMs(uint32_t raw) { return holdStep(raw)*500u; }
constexpr uint32_t withHoldStep(uint32_t raw,unsigned step) {
    return (raw&~0x70000000u)|(step<<28);
}
constexpr unsigned naming(uint32_t raw) { return (raw>>24)&0x8fu; }
constexpr uint32_t withNaming(uint32_t raw,unsigned rule) {
    return (raw&0x70ffffffu)|((rule&0x8fu)<<24);
}
constexpr bool valid(uint32_t raw) {
    return holdStep(raw)<=6 && names::pattern(naming(raw))<names::Count && position(raw)<6 && transparency(raw)<=100 && countdown(raw)<6 && (raw&3)<3 && modeOf(raw)<KeyCount;
}
constexpr unsigned fps(uint32_t raw) { return raw&128 ? 30 : 60; }
constexpr unsigned qp(uint32_t raw) { return 20+4*(raw&3); }
constexpr unsigned resolution(uint32_t raw) { return raw&4 ? 1080 : 720; }
constexpr uint64_t Reserve=128ULL*1024*1024;
// Medium quality, first shortcut, 3 s countdown, top right, 1.5 s hold.
constexpr uint32_t Default=withHoldStep(withPosition(withCountdown(
    withTransparency(withMode(1,Capture),DefaultCapsuleAlpha),3),2),3);
constexpr unsigned GapMin=100, GapStep=10, GapMaxStep=30, DefaultGapStep=8;
constexpr unsigned gapMs(unsigned step) { return GapMin+step*GapStep; }
enum class VideoLayer : uint8_t { Menu, Overlays, Badge, Volume, Quick, Power, Count };
constexpr unsigned LayerCount=unsigned(VideoLayer::Count);
constexpr uint8_t layerBit(VideoLayer layer) { return 1u<<unsigned(layer); }
constexpr uint8_t AllLayers=(1u<<LayerCount)-1;
constexpr uint8_t DefaultLayers=AllLayers^layerBit(VideoLayer::Badge);
constexpr uint32_t PauseRecording=7,ResumeRecording=8;
// The home row still fits in Info. Zero hold with an enabled key means tap.
constexpr uint32_t showRecord(uint32_t raw,shortcut::Binding b) {
    return withHoldStep(withMode(raw,b.enabled()?b.key:0),b.trigger==shortcut::Long?b.step:0);
}
namespace timer {
constexpr unsigned MaxHours=4,MaxSeconds=MaxHours*3600;
static_assert(MaxSeconds<=UINT16_MAX);
constexpr bool valid(unsigned seconds) { return seconds<=MaxSeconds; }
// UI memory is separate from the armed stop time. Slot identity matters even
// when a custom duration equals another slot or a built-in preset.
struct QuickPicks {
    static constexpr unsigned minutes[]={5,10,15,30,60};
    static constexpr unsigned Fixed=sizeof minutes/sizeof *minutes,Custom=3,Count=Fixed+Custom,None=Count;
    static constexpr uint16_t DefaultSeconds=3*60;
    uint16_t custom[Custom]{DefaultSeconds,DefaultSeconds,DefaultSeconds};
    uint8_t selected=0;
    constexpr bool operator==(const QuickPicks&) const = default;
    constexpr bool valid() const {
        for(auto seconds:custom) if(!seconds || !timer::valid(seconds)) return false;
        return selected<=None;
    }
};
// Uses the same first-frame and pause-adjusted seconds as the elapsed clock.
constexpr unsigned shown(unsigned limit,bool live,uint64_t elapsed) {
    return !live?limit:elapsed>=limit?0u:limit-unsigned(elapsed);
}
constexpr uint64_t request(unsigned seconds) { return (0xeeULL<<56)|(2ULL<<32)|seconds; }
// Send the complete picker in one settings IPC, without changing the armed timer.
constexpr unsigned PicksOption=0xed;
constexpr uint64_t picksRequest(const QuickPicks& p) {
    return (uint64_t(PicksOption)<<56)|(uint64_t(p.selected)<<48)|(uint64_t(p.custom[2])<<32)|
           (uint64_t(p.custom[1])<<16)|p.custom[0];
}
constexpr QuickPicks unpackPicks(uint64_t v) {
    return {{uint16_t(v),uint16_t(v>>16),uint16_t(v>>32)},uint8_t(v>>48)};
}
constexpr bool due(uint64_t startMs,uint64_t nowMs,unsigned seconds) {
    return seconds && startMs && nowMs>=startMs && nowMs-startMs>=seconds*1000ULL;
}
}
struct Preferences {
    uint32_t config=Default;
    uint32_t countdownAlpha=DefaultCountdownAlpha;
    bool mp4=false;
    uint8_t gapStep=DefaultGapStep;
    uint8_t layers=DefaultLayers;
    shortcut::Set bindings{};
    uint16_t stopSeconds=0;
};
constexpr uint64_t updateRequest(uint32_t raw,unsigned countAlpha) {
    // High word zero means keep the saved countdown value (e.g. shortcut edits).
    return uint64_t(raw)|(uint64_t(countAlpha+1)<<32);
}
// High word: low byte is transparency + 1, next byte is 1 MKV or 2 MP4.
// A zero byte leaves that preference untouched.
constexpr uint64_t formatRequest(uint32_t raw,bool mp4) {
    return raw | (uint64_t(mp4?2:1)<<40);
}
constexpr uint64_t tapGapRequest(uint32_t raw,unsigned step) {
    return raw | (uint64_t(step+1)<<56);
}
constexpr uint64_t layerRequest(uint32_t raw,VideoLayer layer,bool enabled) {
    return raw | (uint64_t(0xf2u+2u*unsigned(layer)+enabled)<<56);
}
inline bool applyUpdate(Preferences& prefs,uint64_t request) {
    const unsigned alpha=(request>>32)&255, format=(request>>40)&255, capture=(request>>48)&255, gap=request>>56;
    if(gap==0xee) {
        if(request!=timer::request(uint32_t(request)) || !timer::valid(uint32_t(request))) return false;
        prefs.stopSeconds=uint16_t(request);
        return true;
    }
    if(gap==shortcut::Option) {
        auto bindings=shortcut::Set::unpack(request);
        if(!bindings.valid() || shortcut::request(bindings)!=request) return false;
        prefs.bindings=bindings;
        prefs.config=showRecord(prefs.config,bindings.action[shortcut::Record]);
        return true;
    }
    if(gap>=0xf2 && gap<0xf2+2*LayerCount) {
        if(alpha || format || capture || !valid(uint32_t(request))) return false;
        const auto bit=1u<<((gap-0xf2)/2);
        prefs.layers=(gap&1)?prefs.layers|bit:prefs.layers&~bit;
        return true;
    }
    if(!valid(uint32_t(request)) || alpha>101 || format>2 || capture || gap>GapMaxStep+1) return false;
    prefs.config=showRecord(uint32_t(request),prefs.bindings.action[shortcut::Record]);
    if(alpha) prefs.countdownAlpha=alpha-1;
    if(format) prefs.mp4=format==2;
    if(gap) prefs.gapStep=gap-1;
    return true;
}
constexpr unsigned capsuleChoice(uint32_t raw) { return raw&256?6:position(raw); }
constexpr uint32_t withCapsule(uint32_t raw,unsigned choice) {
    return choice==6 ? raw|256u : withPosition(raw&~256u,choice);
}
constexpr unsigned capsuleStep(uint32_t raw) { return (capsuleChoice(raw)+1)%7; }
constexpr uint32_t withCapsuleStep(uint32_t raw,unsigned step) { return withCapsule(raw,step?step-1:6); }
struct Info {
    uint32_t bytes;
    uint16_t stopSeconds,reserved;
    uint64_t total, seconds, freeBytes;
    uint32_t config, active, height, fps10;
    char status[48];
    uint8_t recordingId[16];
    uint32_t enabled, busy;
    uint8_t countdownAlpha, gapStep;
    uint8_t videoFlags, captureStatus; // video: bit 0 MP4, bits 1..6 layers, bit 7 paused. Capture: record tap count and failure bit.
    uint32_t connections;
};
static_assert(sizeof(Info)==128);
inline bool paused(const Info &info) { return info.active==1 && (info.videoFlags&128); }
inline uint64_t remaining(const Info &i) {
    if(!i.active || i.seconds<5 || !i.total || i.freeBytes<=Reserve) return 0;
    return (i.freeBytes-Reserve)/(i.total/i.seconds+1);
}
struct Hold {
    uint64_t since{};
    unsigned previous{},previousMs{};
    bool latched{},down{};
    bool update(unsigned mode,uint32_t buttons,bool capture,uint64_t ms,unsigned threshold,bool instant=false) {
        const bool held=(instant || threshold) && mode && mode<KeyCount && (mode==Capture ? capture :
                        (buttons&masks[mode])==masks[mode]);
        if(previous!=mode || previousMs!=threshold || !held || !down) {
            since=ms; previous=mode; previousMs=threshold; latched=false;
        }
        down=held;
        if(!held || latched || ms-since<threshold) return false;
        latched=true;
        return true;
    }
};
// The three gestures share one sample. A click on Capture has already been
// debounced on release, whereas an ordinary chord fires on its down edge.
struct ShortcutInput {
    Hold holds[shortcut::Count]{};
    bool fast=false;
    unsigned sample(const shortcut::Set& set,uint32_t buttons,bool capture,unsigned taps,bool menu,uint64_t now) {
        unsigned fired=0;
        fast=false;
        for(unsigned i=0;i<shortcut::Count;++i) {
            const auto b=set.action[i];
            const bool instant=b.trigger==shortcut::Tap && !b.capture();
            const auto key=menu || !b.enabled() || b.click()?0u:b.key;
            if(holds[i].update(key,buttons,capture,now,instant?0:b.step*500,instant) ||
               (!menu && b.click() && b.taps==taps)) fired|=1u<<i;
            fast|=instant || holds[i].down;
        }
        return fired;
    }
};
}
