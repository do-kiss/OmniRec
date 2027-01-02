#pragma once
#include <cstdint>
#include <cstring>

namespace omnirec::media {
// Big-endian, per part. The video duration excludes any audio that trails it.
// Both muxers store length-prefixed AVC samples and 48 kHz stereo S16 PCM.
constexpr char BoxId[]="OmniRec-AVS-v001";
constexpr char TagName[]="OMNIREC_AV_V1";
struct Stats {
    uint32_t frames{},videoBytes{},audioBytes{};
    uint64_t videoUs{};
    unsigned width{},height{},profile{},target{};
    unsigned hz=48000,bits=16,channels=2;
};
struct Packed {
    uint8_t data[30]{};
    explicit Packed(const Stats& s) {
        unsigned n=0;
        auto put=[&](uint64_t x,unsigned size) {
            while(size) data[n++]=uint8_t(x>>(8*--size));
        };
        put(s.frames,4); put(s.videoBytes,4); put(s.audioBytes,4);
        put(s.videoUs,8); put(s.width,2); put(s.height,2);
        put(s.profile,1); put(s.target,1);
        put(s.hz,2); put(s.bits,1); put(s.channels,1);
    }
};
constexpr unsigned TagSize=9+sizeof(TagName)-1+sizeof(Packed);
constexpr unsigned BoxSize=24+sizeof(Packed);
static_assert(sizeof(BoxId)==17 && TagSize<127);
inline void writeTag(uint8_t* p,const Stats& s) {
    constexpr unsigned len=sizeof(TagName)-1;
    p[0]=0x67; p[1]=0xc8; p[2]=0x80+TagSize-3;
    p[3]=0x45; p[4]=0xa3; p[5]=0x80+len;
    std::memcpy(p+6,TagName,len);
    p[6+len]=0x44; p[7+len]=0x85; p[8+len]=0x80+sizeof(Packed);
    std::memcpy(p+9+len,Packed(s).data,sizeof(Packed));
}
}
