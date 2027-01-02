#pragma once
#include <cstdint>
#include "features.hpp"
namespace omnirec {
// Bind the gesture to the command that was available on press. A state
// change during a hold must never turn a start into a stop or vice versa.
struct RecordHold {
    static constexpr uint64_t durationNs=800000000;
    uint64_t since=0;
    unsigned command=0;
    float fill=0;

    bool update(uint64_t now,unsigned available,bool pressed,bool held,uint64_t pressTime,
                uint64_t threshold=durationNs) {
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
        if(elapsed<threshold) {
            fill=float(elapsed)/threshold;
            return false;
        }
        command=0;
        fill=1;
        return true;
    }
};

// Pause and resume require separate holds. Bind the command on the first
// press so repeats and external state changes cannot reverse the action.
struct PauseGesture {
    static constexpr uint64_t durationNs=500000000;
    RecordHold hold{};
    bool wasDown=false;
    unsigned update(uint64_t now,bool pressed,bool down,bool available,bool paused) {
        const bool edge=pressed && !wasDown;
        wasDown=down;
        const auto command=paused?ResumeRecording:PauseRecording;
        if(!hold.update(now,available?command:0,edge,down,now,durationNs)) return 0;
        hold={};
        return command;
    }
};
}
