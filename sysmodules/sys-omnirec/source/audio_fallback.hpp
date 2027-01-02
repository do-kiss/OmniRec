#pragma once
#include <cstdint>
#include <cstddef>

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
// Native packets can arrive on time but contain only zero samples.
// Keep their timeline until a second source actually delivers sound.
struct SilenceProbe {
    uint64_t quietSince{},packet{},alternate{};
    bool probing{};
    bool primary(uint64_t now,bool audible) {
        if(audible || !recent(now,packet,160*Ms)) *this={};
        packet=now;
        if(!audible && !quietSince) quietSince=now;
        probing=quietSince && now-quietSince>=350*Ms;
        return !probing || !recent(now,alternate,100*Ms);
    }
    bool fallback(uint64_t now,bool audible) {
        if(!recent(now,packet,160*Ms)) return true;
        if(!probing) return false;
        if(audible) alternate=now;
        return recent(now,alternate,100*Ms);
    }
};
// Per input, count silence by stereo samples, not by scheduler time.
// A silent loading screen is not a failure. Only fresh nonzero data on a
// competing route is evidence for replacing an otherwise healthy stream.
struct InputHealth {
    uint64_t frames{},quiet{},longest{},last{},nonzero{},used{};
    unsigned quietRuns{},returns{};
    static constexpr uint64_t threshold=48000*350/1000;
    void observe(uint64_t now,size_t bytes,bool audible) {
        if(!recent(now,last,160*Ms)) quiet=0;
        last=now;
        frames+=bytes/4;
        if(audible) {
            if(quiet>=threshold) ++returns;
            quiet=0;
            nonzero=now;
        } else {
            const bool wasQuiet=quiet>=threshold;
            quiet+=bytes/4;
            if(!wasQuiet && quiet>=threshold) ++quietRuns;
            if(quiet>longest) longest=quiet;
        }
    }
    bool prefer(uint64_t now) const {
        return recent(now,last,160*Ms) && quiet<threshold;
    }
};
// Timestamp the end of PCM at acquisition. Subtract any unread tail when
// splitting a backlog into packets, not the time the SD worker finishes.
constexpr uint64_t pcmEndUs(uint64_t now,size_t unreadBytes) {
    const uint64_t queued=uint64_t(unreadBytes)*1000/192;
    return now>queued?now-queued:0;
}
constexpr unsigned retryMs(unsigned failures) {
    return failures<=1?100:failures==2?300:failures==3?1000:failures==4?2500:5000;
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
        after=now+Ms*retryMs(failures);
    }
};
}
