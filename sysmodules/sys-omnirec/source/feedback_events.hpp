#pragma once
#include "feedback.hpp"
#include <atomic>

namespace omnirec::feedback {
// Producers hold the recorder mutex. A stale menu close may only cancel its
// own preview. The input thread always takes the latest complete command.
inline constinit Profile profile{};
inline constinit std::atomic<uint64_t> event{};
inline constinit std::atomic<void(*)()> wake{};
inline constinit bool previewing=false,recording=false;
// Countdown previews share an absolute deadline with the menu. No HUD or
// recording state is changed. Only the recorder writes this snapshot.
inline constinit std::atomic<uint64_t> previewClock{};
inline uint64_t previewDeadline() { return previewClock.load()>>3; }
inline uint32_t previewRing(uint64_t now) {
    const auto clock=previewClock.load();
    const auto end=clock>>3;
    const unsigned total=clock&7;
    if(!total || end<=now) return 0;
    const auto left=end-now;
    return (total<<16)|uint32_t(left>total*1000?total*1000:left);
}
inline Effect runningLight() { return recording?profile.scenes[Running]:Effect{}; }
inline void submit(Effect effect,Effect loop={},unsigned seconds=0) {
    event.store((uint64_t(loop.pack())<<32)|(seconds<<29)|effect.pack(),std::memory_order_release);
    if(auto signal=wake.load()) signal();
}
inline void notify(unsigned scene=Count) {
    if(previewing) previewClock.store(0);
    previewing=false;
    recording=scene==Start;
    submit(scene<Count?profile.scenes[scene]:Effect{},runningLight());
}
inline void endPreview(uint64_t now) {
    if(!previewing) return;
    previewing=false;
    const auto until=previewClock.exchange(0)>>3;
    if(now<until) submit({},runningLight());
}
inline void preview(Effect e,unsigned seconds,uint64_t now) {
    const auto until=now+(seconds?seconds*1000:duration(e));
    previewClock.store((until<<3)|seconds);
    previewing=true;
    submit(e,runningLight(),seconds);
}
}
