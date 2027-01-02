#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace nxrec {
struct Header {
    uint32_t magic;
    uint16_t version, flags;
    uint32_t width, height, age, length, crop, seq;
};
static_assert(sizeof(Header)==32);

struct Span { const uint8_t *data{}; size_t size{}; };
struct Unit { Span sps, pps, slice; bool key{}; };

// Frame Tap emits parameter sets followed by exactly one NVENC slice.
// Stop scanning at the slice: reading every byte at 60 fps is unnecessary.
inline bool parse(const uint8_t *p,size_t n,Unit &au) {
    au = {};
    auto prefix = [](const uint8_t *b,size_t len) -> size_t {
        if(len<4 || b[0] || b[1]) return 0;
        if(b[2]==1) return 3;
        return len>=5 && !b[2] && b[3]==1 ? 4 : 0;
    };
    while(n) {
        size_t start=prefix(p,n);
        if(!start) return false;
        p+=start; n-=start;
        unsigned type=p[0]&31;
        if(type==1 || type==5) {
            au.key=type==5;
            au.slice={p,n};
            return n>1 && au.sps.size>=4 && au.pps.size>=2;
        }
        if(type!=7 && type!=8 && type!=9 && type!=6) return false;
        size_t length=1;
        while(length<n && !prefix(p+length,n-length)) ++length;
        if(type==7 || type==8) {
            if(length>256) return false;
            (type==7?au.sps:au.pps)={p,length};
        }
        p+=length; n-=length;
    }
    return false;
}
}
