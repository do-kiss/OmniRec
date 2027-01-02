#pragma once
#include "feedback.hpp"
#include <atomic>

namespace omnirec::feedback {
// Producers hold the recorder mutex. A stale menu close may only cancel its
// own preview. The input thread always takes the latest complete command.
inline constinit Profile profile{};
inline constinit Mode mode=Mode::Default;
// Only the input thread reads this flag. The profile itself stays under
// the recorder mutex, and is scanned only on load or a settings change.
inline constinit std::atomic<bool> needsSource{};
inline void refreshRouting() {
    for(const auto& e:profile.scenes) if(e.enabled()) { needsSource=true; return; }
    needsSource=false;
}
inline constinit std::atomic<uint64_t> event{};
inline constinit std::atomic<bool> lightBusy{};
// Called with the recorder mutex held, so no producer can enqueue a cue
// until the probe returns. The consumer marks busy before taking the event.
inline bool canProbeLight() { return !event.load() && !lightBusy.load(); }
inline constinit std::atomic<unsigned> owner{},previewResult{};
inline constinit std::atomic<void(*)()> wake{};
inline constinit bool previewing=false,mayBePlaying=false;
inline constinit Scene activeLoop=Count;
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
inline Effect stateLight() { return isLoop(activeLoop)?profile.scenes[activeLoop]:Effect{}; }
inline void submit(Effect effect,Effect loop={},unsigned seconds=0,unsigned source=0) {
    // A disabled scene still has to silence its predecessor. Consecutive
    // silent states need no HID thread wake when feedback is off.
    const bool enabled=effect.enabled() || loop.light;
    if(!enabled && !mayBePlaying && !previewing) return;
    mayBePlaying=enabled;
    // Each packed effect occupies 28 bits. Keep routing in the same snapshot.
    if(!previewing) source=owner.load();
    event.store((uint64_t(source)<<60)|(uint64_t(previewing)<<28)|(uint64_t(loop.pack())<<32)|(seconds<<29)|effect.pack(),std::memory_order_release);
    if(auto signal=wake.load()) signal();
}
inline void notify(unsigned scene=Count) {
    if(previewing) previewClock.store(0);
    previewing=false;
    // One snapshot replaces both the transient cue and the previous state's LED.
    activeLoop=scene==Pause?Paused:(scene==Start || scene==Resume)?Running:Count;
    submit(scene<Count?profile.scenes[scene]:Effect{},stateLight());
}
inline void endPreview(uint64_t now) {
    if(!previewing) return;
    previewing=false;
    const auto until=previewClock.exchange(0)>>3;
    if(now<until) submit({},stateLight());
}
inline void preview(Effect e,unsigned seconds,uint64_t now,unsigned source=0) {
    previewResult.store(0);
    const auto until=now+(seconds?seconds*1000:duration(e));
    previewClock.store((until<<3)|seconds);
    previewing=true;
    submit(e,stateLight(),seconds,source);
}
}
