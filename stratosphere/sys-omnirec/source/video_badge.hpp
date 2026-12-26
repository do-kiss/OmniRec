#pragma once
#include <cmath>
#include <cstring>
#include <cstdint>
#include <math.h>
// Rasterize only the resting capsule, using the launcher's exact glyphs,
// colours and swizzle. No additional VI surface or full-screen render pass.
namespace video_badge {
#include "../../../launcher/source/indicator.h"
constexpr unsigned Width=HudWidth,Height=BannerHeight,Page=1u<<30;
constexpr size_t Bytes=Width*128*sizeof(HudPixel);
struct Point { unsigned x,y; };
inline Point position(unsigned key) {
    const unsigned slot=(key>>26)&7;
    constexpr unsigned left[]={11,535,1057};
    return {left[slot%3],slot<3?20u:650u};
}
inline void render(void *scratch,unsigned key) {
    auto buf=static_cast<HudPixel*>(scratch);
    std::memset(buf,0,Bytes);
    // Top row in texture space, translated to one of six destinations by VIC.
    hudSlot=2;
    capsule(buf,key&0x7ffffu,FlightEnd,FlightEnd,0);
    const unsigned opacity=100-((key>>19)&127);
    for(unsigned i=0;i<Bytes/sizeof(*buf);i++) {
        const unsigned c=buf[i];
        if(c) buf[i]=(((c>>12)*17*opacity+50)/100<<24) |
                     (((c&15)|((c&240)<<4)|((c&3840)<<8))*17);
    }
}
}
