#pragma once
#include <cstdint>

namespace omnirec::capture {
constexpr unsigned MinFirmwareMajor=17;
constexpr unsigned MaxFirmwareMajor=23;
constexpr bool supportsFirmware(unsigned major, bool newerThanBuild) {
    return major>=MinFirmwareMajor && major<=MaxFirmwareMajor && !newerThanBuild;
}

constexpr uint64_t IdleNs=2'000'000'000ull;
constexpr uint32_t Size720=(1280u<<16)|720u;
constexpr uint32_t Size1080=(1920u<<16)|1080u;
// A 30 MiB loan leaves room for System Settings on the 467 MiB pool.
// Never shrink a locked 1080p session based on a temporary HOME surface.
constexpr unsigned loanLimit(unsigned resolution,uint32_t lock,bool smallSource) {
    if(lock==Size1080) return 42;
    return resolution==720 || lock==Size720 || smallSource ? 30 : 42;
}
// A 720p crop on a 1080p slot is a budget hint, not an output lock.
constexpr bool handheldCrop(uint64_t app,uint64_t presenter,uint32_t crop,bool origin,uint64_t ageNs) {
    return app && app==presenter && origin && crop==Size720 && ageNs<500000000ull;
}
struct PinRetry {
    uint64_t after{};
    unsigned consecutive{};
    bool ready(uint64_t now) const { return now>=after; }
    void success() { *this={}; }
    void fail(uint64_t now) {
        if(consecutive<4) ++consecutive;
        after=now+(consecutive==1?50000000ull:consecutive==2?250000000ull:
                   consecutive==3?1000000000ull:3000000000ull);
    }
};
// A session keeps its source identity even when a new 100D PID registers.
constexpr bool returningFromAlbum(bool albumSurface,uint64_t pid,bool home,bool web) {
    return albumSurface && pid && home && !web;
}
struct HomeProbe {
    uint64_t next{}, owner{}, edge{};
    unsigned misses{};
    bool due(uint64_t now,uint64_t pid,uint64_t press) const {
        return !pid || pid!=owner || press!=edge || now>=next;
    }
    void missed(uint64_t now,uint64_t pid,uint64_t press) {
        if(owner!=pid || edge!=press) misses=0;
        owner=pid;
        edge=press;
        if(misses<3) ++misses;
        next=now+uint64_t(misses)*1000000000ull;
    }
};
struct AlbumRecovery {
    uint64_t token{},since{},baseline{};
    bool ready(uint64_t hold,uint64_t now,bool safe,uint64_t freeMb) {
        if(!safe || freeMb<90) { *this={}; return false; }
        if(token!=hold || freeMb+2<baseline || freeMb>baseline+2) {
            *this={hold,now,freeMb};
            return false;
        }
        // With ample headroom require at least three 50 ms samples.
        // Tight pools retain the longer settling interval.
        return now-since>=(baseline>=180 && freeMb>=180 ? 100'000'000ull : 250'000'000ull);
    }
};
}
