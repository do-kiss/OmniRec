#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include "features.hpp"

namespace omnirec {
constexpr uint32_t UltraDefault=0x8300;
inline uint32_t combo(const char *s) {
    static constexpr const char *names[]={"A","B","X","Y","LS","RS","L","R","ZL","ZR","PLUS","MINUS","DLEFT","DUP","DRIGHT","DDOWN"};
    uint32_t result=0;
    while(*s) {
        char part[12]={};
        unsigned n=0;
        while(*s && *s!='+') {
            char c=*s++;
            if(c==' '||c=='\t') continue;
            if(n>=sizeof(part)-1) return 0;
            part[n++]=c>='a'&&c<='z'?char(c-32):c;
        }
        if(*s) ++s;
        unsigned i=0;
        while(i<16 && std::strcmp(part,names[i])) ++i;
        if(i==16) return 0;
        result|=1u<<i;
    }
    return result;
}
inline bool conflicts(unsigned index,uint32_t launch) {
    if(index==0 || index==Capture || index>=KeyCount || !launch) return false;
    const auto both=masks[index]&launch;
    return both==launch || both==masks[index];
}
inline uint32_t blockedBy(uint32_t launch) {
    uint32_t bits=0;
    for(unsigned n=1;n<KeyCount;n++) if(conflicts(n,launch)) bits|=1u<<n;
    return bits;
}
inline uint32_t effective(uint32_t config,uint32_t launch,uint32_t reserved=0) {
    auto free=[&](unsigned mode){ return !(reserved&(1u<<mode)) && !conflicts(mode,launch); };
    if(free(modeOf(config))) return config;
    for(unsigned n:{2u,1u,3u,4u})
        if(free(n)) return withMode(config,n);
    return withMode(config,0);
}
// Scene 1: live timer, 4: waiting for keyframe, 11..15: countdown.
inline unsigned visual(uint64_t now,uint64_t deadline,bool recording,bool menu) {
    if(menu) return 0;
    if(deadline) return now>=deadline?4:11+(deadline-now-1)/1000;
    return recording?1:0;
}
// 5: flushing, 6: success, 7: error, 8: no frames received.
constexpr unsigned resultScene(bool closed,bool saved,bool interrupted) {
    return !closed || interrupted ? 7 : saved ? 6 : 8;
}
}
