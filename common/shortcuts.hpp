#pragma once
#include <cstdint>

namespace omnirec {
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
namespace shortcut {
enum Action : uint8_t { Record, Pause, Replay, Count };
enum Trigger : uint8_t { Off, Tap, Long };
struct Binding {
    uint8_t key=Capture, trigger=Long, step=3, taps=2;
    constexpr bool enabled() const { return trigger!=Off; }
    constexpr bool capture() const { return enabled() && key==Capture; }
    constexpr bool click() const { return capture() && trigger==Tap; }
    constexpr bool valid() const {
        return key && key<KeyCount && trigger<=Long && step>=1 && step<=6 && (taps==2 || taps==3);
    }
    constexpr uint64_t bits() const { return key | trigger<<5 | step<<7 | (taps-2)<<10; }
    static constexpr Binding from(uint64_t n) {
        return {uint8_t(n&31),uint8_t(n>>5&3),uint8_t(n>>7&7),uint8_t(2+(n>>10&1))};
    }
};
constexpr bool overlap(Binding a,Binding b) {
    if(!a.enabled() || !b.enabled()) return false;
    if(a.capture() || b.capture())
        return a.capture() && b.capture() && a.trigger==b.trigger && (a.trigger==Long || a.taps==b.taps);
    const auto both=masks[a.key]&masks[b.key];
    return both==masks[a.key] || both==masks[b.key];
}
// Identical to the order in the chooser. Capture has three separate slots.
inline constexpr uint8_t order[]={Capture,1,6,7,8,2,9,10,11,12,13,4,14,15,16,17,18,19,20,21,22,3,23,24,25,26,27,28,29,30};
static_assert(sizeof order==KeyCount-1);
struct Set {
    Binding action[Count]={{Capture,Long,3,2},{Capture,Tap,3,2},{Capture,Tap,3,3}};
    constexpr uint64_t pack() const {
        return action[0].bits() | action[1].bits()<<11 | action[2].bits()<<22;
    }
    static constexpr Set unpack(uint64_t n) {
        return {{Binding::from(n),Binding::from(n>>11),Binding::from(n>>22)}};
    }
    constexpr bool usesCapture() const {
        for(auto b:action) if(b.capture()) return true;
        return false;
    }
    constexpr unsigned tapMask() const {
        unsigned mask=0;
        for(auto b:action) if(b.click()) mask|=1u<<(b.taps-2);
        return mask;
    }
    constexpr unsigned conflict(unsigned index,Binding candidate) const {
        for(unsigned i=0;i<Count;++i) if(i!=index && overlap(action[i],candidate)) return i;
        return Count;
    }
    constexpr bool valid() const {
        for(auto b:action) if(!b.valid()) return false;
        for(unsigned i=0;i<Count;++i) if(conflict(i,action[i])!=Count) return false;
        return true;
    }
    constexpr Set available(uint32_t reserved) const {
        Set result=*this;
        for(auto& b:result.action) if(!b.capture() && (reserved & (1u<<b.key))) b.trigger=Off;
        return result;
    }
    // Mode changes can only reassign the edited action. A deliberate key
    // choice is handled separately, so it never silently moves a binding.
    constexpr bool resolve(unsigned index,Binding& candidate,uint32_t reserved) const {
        if(!candidate.enabled()) return true;
        unsigned start=0;
        while(start<sizeof order && order[start]!=candidate.key) ++start;
        auto free=[&] { return !(reserved & (1u<<candidate.key)) && conflict(index,candidate)==Count; };
        for(unsigned i=0;i<sizeof order;++i) {
            candidate.key=order[(start+i)%sizeof order];
            if(free()) return true;
            if(candidate.click()) {
                candidate.taps=5-candidate.taps;
                if(free()) return true;
                candidate.taps=5-candidate.taps;
            }
        }
        return false;
    }
    constexpr Set exchanged(unsigned a,unsigned b) const {
        Set result=*this;
        result.action[a]=action[b];
        result.action[b]=action[a];
        return result;
    }
};
// A resident module from the previous test build must reject this payload.
inline constexpr uint8_t Option=0xef;
constexpr uint64_t request(Set set) { return (uint64_t(Option)<<56)|set.pack(); }
}
}
