#pragma once
#include <cstdint>
namespace omnirec {
// Bind the gesture to the command that was available on press. A state
// change during a hold must never turn a start into a stop or vice versa.
struct RecordHold {
    static constexpr uint64_t durationNs=800000000;
    uint64_t since=0;
    unsigned command=0;
    float fill=0;

    bool update(uint64_t now,unsigned available,bool pressed,bool held,uint64_t pressTime) {
        if(!available || !held || (command && available!=command)) {
            *this={};
            return false;
        }
        if(pressed && !command) {
            command=available;
            since=pressTime;
        }
        if(!command) return false;
        const auto elapsed=now-since;
        if(elapsed<durationNs) {
            fill=float(elapsed)/durationNs;
            return false;
        }
        command=0;
        fill=1;
        return true;
    }
};
}
