#pragma once
#include <cstdint>
#include "filenames.hpp"

namespace omnirec {
constexpr uint32_t DefaultCountdownAlpha=20,DefaultCapsuleAlpha=35;
constexpr unsigned Capture=5;
constexpr uint32_t masks[]={
    0x0000, // 关闭
    0x8300, // ZL+ZR+DDOWN
    0x80c0, // L+R+DDOWN
    0x0030, // LS+RS
    0x8800, // MINUS+DDOWN
    0x0000, // 截图键
    0x4300, // ZL+ZR+DRIGHT
    0x2300, // ZL+ZR+DUP
    0x1300, // ZL+ZR+DLEFT
    0x40c0, // L+R+DRIGHT
    0x20c0, // L+R+DUP
    0x10c0, // L+R+DLEFT
    0x8040, // L+DDOWN
    0x8080, // R+DDOWN
    0x0700, // ZL+ZR+PLUS
    0x04c0, // L+R+PLUS
    0x0b00, // ZL+ZR+MINUS
    0x08c0, // L+R+MINUS
    0x0900, // ZL+MINUS
    0x0a00, // ZR+MINUS
    0x0500, // ZL+PLUS
    0x0600, // ZR+PLUS
    0x0c00, // MINUS+PLUS
    0x8060, // L+DDOWN+RS
    0x00d0, // L+R+LS
    0x00e0, // L+R+RS
    0x0310, // ZL+ZR+LS
    0x0320, // ZL+ZR+RS
    0x0340, // ZL+ZR+L
    0x0380, // ZL+ZR+R
    0x0330, // ZL+ZR+LS+RS
};
constexpr unsigned KeyCount=sizeof masks/sizeof *masks;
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
constexpr unsigned shortcutMode(uint32_t raw) { return holdStep(raw)?modeOf(raw):0; }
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
struct Preferences {
    uint32_t config=Default;
    uint32_t countdownAlpha=DefaultCountdownAlpha;
    bool mp4=false;
    uint8_t replay=1; // 0 disabled, 1 double tap, 2 triple tap
    uint8_t gapStep=DefaultGapStep;
    uint8_t layers=DefaultLayers;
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
constexpr uint64_t replayRequest(uint32_t raw,unsigned mode) {
    return raw | (uint64_t(mode+1)<<48);
}
constexpr uint64_t tapGapRequest(uint32_t raw,unsigned step) {
    return raw | (uint64_t(step+1)<<56);
}
constexpr uint64_t layerRequest(uint32_t raw,VideoLayer layer,bool enabled) {
    return raw | (uint64_t(0xf2u+2u*unsigned(layer)+enabled)<<56);
}
constexpr bool blockCapture(uint32_t raw) {
    return shortcutMode(raw)==Capture;
}
inline bool applyUpdate(Preferences& prefs,uint64_t request) {
    const unsigned alpha=(request>>32)&255, format=(request>>40)&255, capture=(request>>48)&255, gap=request>>56;
    if(gap>=0xf2 && gap<0xf2+2*LayerCount) {
        if(alpha || format || capture || !valid(uint32_t(request))) return false;
        const auto bit=1u<<((gap-0xf2)/2);
        prefs.layers=(gap&1)?prefs.layers|bit:prefs.layers&~bit;
        return true;
    }
    if(!valid(uint32_t(request)) || alpha>101 || format>2 || capture>3 || gap>GapMaxStep+1) return false;
    prefs.config=uint32_t(request);
    if(alpha) prefs.countdownAlpha=alpha-1;
    if(format) prefs.mp4=format==2;
    if(capture) prefs.replay=capture-1;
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
    uint64_t bytes, total, seconds, freeBytes;
    uint32_t config, active, height, fps10;
    char status[48];
    uint8_t recordingId[16];
    uint32_t enabled, busy;
    uint8_t countdownAlpha, gapStep;
    uint8_t videoFlags, captureStatus; // video: bit 0 MP4, bits 1..6 layers. Capture: replay mode and failure bit.
    uint32_t connections;
};
static_assert(sizeof(Info)==128);
inline uint64_t remaining(const Info &i) {
    if(!i.active || i.seconds<5 || !i.total || i.freeBytes<=Reserve) return 0;
    return (i.freeBytes-Reserve)/(i.total/i.seconds+1);
}
struct Hold {
    uint64_t since{};
    unsigned previous{},previousMs{};
    bool latched{},down{};
    bool update(unsigned mode,uint32_t buttons,bool capture,uint64_t ms,unsigned threshold) {
        const bool held=threshold && mode && mode<KeyCount && (mode==Capture ? capture :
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
}
