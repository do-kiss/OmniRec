#pragma once
#include <cstdint>

namespace omnirec::audio {
constexpr uint64_t Ms=1000000;
constexpr bool recent(uint64_t now,uint64_t stamp,uint64_t window) {
    return stamp && (stamp>now || now-stamp<window);
}
// One native PCM packet lasts ~21 ms. Tolerate scheduler jitter without
// delaying a cold start when there has never been a native packet.
constexpr bool nativeReady(uint64_t now,uint64_t last) {
    return recent(now,last,160*Ms);
}
constexpr bool eligible(uint64_t now,uint64_t app,uint64_t presented,uint64_t lastFrame,
                        uint64_t native,bool menu) {
    return app && app==presented && !menu && recent(now,lastFrame,500*Ms) &&
           !nativeReady(now,native);
}
struct Retry {
    uint64_t session{},pid{},after{};
    unsigned failures{};
    bool ready(uint64_t request,uint64_t app,uint64_t now) {
        if(session!=request || pid!=app) *this={request,app};
        return request && app && now>=after;
    }
    void failed(uint64_t now) {
        if(failures<5) ++failures;
        after=now+Ms*(failures==1?100:failures==2?300:failures==3?1000:failures==4?2500:5000);
    }
};
}
