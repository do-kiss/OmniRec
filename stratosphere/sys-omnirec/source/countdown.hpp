#pragma once
#include <atomic>
#include <cstdint>

namespace omnirec {
// Mutations run under the recorder lock. Menu/HUD readers take one snapshot
// without blocking on the recording thread. Low 48 bits are the absolute end
// in ms, high 16 bits the minimum remaining time while a gesture is held.
class CountdownClock {
    static constexpr uint64_t Mask=(1ULL<<48)-1;
    std::atomic<uint64_t> snapshot{0};
    uint64_t freezeAt[2]{};
    void publish(uint64_t end,uint64_t now) {
        uint64_t first=0;
        for(auto at:freezeAt) if(at && (!first || at<first)) first=at;
        // If another source already froze the clock, end was rebased to
        // now. Never count that same pause again when the holds overlap.
        if(first && first<now) first=now;
        const uint64_t floor=first && first<=end ? (end==first?1:end-first) : 0;
        snapshot.store(end|(floor<<48));
    }
public:
    enum Input { Menu, Shortcut };
    static constexpr unsigned IntentMs=500;
    void start(uint64_t end) {
        freezeAt[0]=freezeAt[1]=0;
        snapshot.store(end);
    }
    uint64_t until(uint64_t now) const {
        const auto state=snapshot.load();
        const auto end=state&Mask, floor=state>>48;
        return floor && now+floor>end ? now+floor : end;
    }
    bool held(Input input) const { return freezeAt[input]!=0; }
    void press(Input input,uint64_t now) {
        const auto end=until(now);
        if(held(input) || end<=now) return;
        freezeAt[input]=now+IntentMs;
        publish(end,now);
    }
    void release(Input input,uint64_t now) {
        if(!held(input)) return;
        const auto end=until(now);
        freezeAt[input]=0;
        publish(end,now);
    }
    void expire(uint64_t now) {
        // A killed OVL or stalled input thread cannot freeze recording forever.
        // Allow 500 ms beyond the longest legal hold for each input.
        if(held(Menu) && now>=freezeAt[Menu]+800) release(Menu,now);
        if(held(Shortcut) && now>=freezeAt[Shortcut]+3000) release(Shortcut,now);
    }
};
}
