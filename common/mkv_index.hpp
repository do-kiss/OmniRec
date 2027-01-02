#pragma once
#include "timestamps.hpp"

namespace omnirec::matroska {
// Segment stays open-ended until the final index has been written.
typedef struct { uint8_t data[1024]; unsigned n; } Header;
static void put(Header *h,uint64_t value,unsigned bytes) {
    while(bytes) h->data[h->n++]=value>>(8*--bytes);
}
static unsigned begin(Header *h,uint32_t id) {
    put(h,id,id>0xffffff?4:id>65535?3:id>255?2:1);
    put(h,0,4);
    return h->n;
}
static void end(Header *h,unsigned offset,unsigned external) {
    unsigned n=h->n;
    h->n=offset-4;
    put(h,0x10000000u+(n-offset)+external,4);
    h->n=n;
}
static void number(Header *h,unsigned id,unsigned value) {
    unsigned mark=begin(h,id);
    put(h,value,4);
    end(h,mark,0);
}
// One part is below 4 GiB. Thin the keyframe table in place on long
// recordings, retaining the first IDR and every other indexed IDR.
struct MkvIndex {
    struct Point { uint32_t ms,offset; };
    static constexpr unsigned Capacity=1664;
    Point points[Capacity];
    uint32_t base,tracks,tags,count,stride,remaining;

    void key(uint32_t ms,uint64_t at) {
        if(remaining) { --remaining; return; }
        if(count && ms<=points[count-1].ms) return;
        if(count==Capacity) {
            count/=2;
            for(unsigned i=1;i<count;++i) points[i]=points[i*2];
            stride*=2;
        }
        points[count++]={ms,uint32_t(at-base)};
        remaining=stride-1;
    }

    template<class File>
    bool finish(File *file,double duration) const {
        using namespace omnirec::dates;
        const auto cues=file->position()-base;
        if(!count || cues>UINT32_MAX) return false;
        Header buf;
        buf.n=0;
        put(&buf,0x1c53bb6b,4);
        put(&buf,0x10000000+19*count,4);
        for(unsigned i=0;i<count;++i) {
            if(buf.n+19>sizeof buf.data) {
                if(!file->append(buf.data,buf.n)) return false;
                buf.n=0;
            }
            put(&buf,0xbb91b384,4); // CuePoint, CueTime
            put(&buf,points[i].ms,4);
            put(&buf,0xb789f78101f184ULL,7); // Track 1, CueClusterPosition
            put(&buf,points[i].offset,4);
        }
        if(!file->append(buf.data,buf.n)) return false;
        const auto length=file->position()-base;

        // Only overwrite placeholders after the sequential writer drains.
        buf.n=0;
        uint64_t bits;
        memcpy(&bits,&duration,sizeof bits);
        put(&buf,0x448988,3);
        put(&buf,bits,8);
        if(!file->patchEnd(base+SeekBytes+DurationOffset,buf.data,buf.n)) return false;
        buf.n=0;
        put(&buf,0x0100000000000000ULL|length,8);
        const auto head=begin(&buf,0x114d9b74);
        auto entry=[&](unsigned id,unsigned offset) {
            const auto seek=begin(&buf,0x4dbb);
            number(&buf,0x53ab,id);
            number(&buf,0x53ac,offset);
            end(&buf,seek,0);
        };
        entry(0x1549a966,SeekBytes);
        entry(0x1654ae6b,tracks);
        entry(0x1254c367,tags);
        entry(0x1c53bb6b,cues);
        end(&buf,head,0);
        return buf.n==8+SeekBytes && file->patchEnd(base-8,buf.data,buf.n);
    }
};

}
