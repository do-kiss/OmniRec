#pragma once
#include "timestamps.hpp"
#include <algorithm>

namespace nxrec {
// Ordinary ISO BMFF. Audio/video payloads are written once. Full index
// pages travel through the same sequential writer as unreferenced bytes
// in mdat. At close only these pages are read, never the media payload.
class Mp4Writer {
    static void put32(uint8_t *p,uint32_t v) {
        p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
    }
    struct Table {
        uint32_t previous{},used{},length{},headerAt{};
        void reset() { previous=used=length=headerAt=0; }
    };
    template<unsigned Capacity>
    struct Page : Table {
        uint8_t data[4+Capacity]{};
        template<class File>
        bool add(File& sink,uint32_t word) {
            if(used==Capacity) {
                // Offsets refer to the page prefix, not an audio/video sample.
                const auto at=sink.position();
                if(at>UINT32_MAX) return false;
                put32(data,previous);
                if(!sink.append(data,sizeof data)) return false;
                previous=at;
                used=0;
            }
            put32(data+4+used,word);
            used+=4; length+=4;
            return true;
        }
        template<class File>
        bool emit(File& sink,uint64_t at,uint64_t mediaEnd) const {
            static_assert(sizeof(sink.buffer)>=Capacity+4);
            auto *scratch=sink.buffer;
            unsigned free=sizeof(sink.buffer);
            uint32_t left=length,link=previous;
            if(used) {
                free-=used;
                std::memcpy(scratch+free,data+4,used);
            }
            // Walk pages backwards. Batch adjacent final table writes in
            // the SD writer's now idle staging buffer.
            while(left) {
                if(!link || free<Capacity+4) {
                    const unsigned n=sizeof(sink.buffer)-free;
                    if(!n || n>left) return false;
                    left-=n;
                    if(!sink.indexWrite(at+left,scratch+free,n)) return false;
                    free=sizeof(sink.buffer);
                    if(!left) break;
                }
                if(!link || uint64_t(link)+sizeof data>mediaEnd) return false;
                free-=Capacity;
                auto *p=scratch+free-4;
                if(!sink.indexRead(link,p,sizeof data)) return false;
                const uint32_t prev=(uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];
                if(prev>=link) return false;
                link=prev;
            }
            return !link;
        }
    };
    Page<4096> timing;
    Page<2048> sizes,videoOffsets,audioOffsets;
    Page<3072> audioChunks;
    Page<512> keys;
    uint8_t buf[2048]{};
    unsigned pos{},extra{},mdat{},frames{},chunks{},lastChunk{},run{},delta{},lastStep{};
    uint64_t lastTick{},samples{};
    uint32_t videoBytes{};
    bool withAudio{};
    void bytes(const void *data,unsigned n) {
        if(pos+n<=sizeof buf) std::memcpy(buf+pos,data,n);
        pos+=n;
    }
    void zero(unsigned n) {
        if(pos+n<=sizeof buf) std::memset(buf+pos,0,n);
        pos+=n;
    }
    void u8(unsigned v) { if(pos<sizeof buf) buf[pos]=v; ++pos; }
    void u16(unsigned v) { u8(v>>8); u8(v); }
    void u32(uint32_t v) { u16(v>>16); u16(v); }
    void u64(uint64_t v) { u32(v>>32); u32(v); }
    unsigned box(const char *type) {
        const unsigned at=pos;
        u32(0); bytes(type,4);
        return at;
    }
    void end(unsigned at,unsigned before=0) {
        const unsigned stop=pos;
        pos=at; u32(stop-at+extra-before); pos=stop;
    }
    void matrix() {
        u32(65536); zero(12); u32(65536); zero(12); u32(1u<<30);
    }
    void times(uint64_t created,unsigned scale,uint64_t duration) {
        u32(1u<<24); u64(created); u64(created); u32(scale); u64(duration);
    }
    void table(const char *name,Table& data,unsigned stride,bool sampleSize=false) {
        u32(16+(sampleSize?4:0)+data.length); bytes(name,4); u32(0);
        if(sampleSize) u32(0);
        u32(data.length/stride);
        data.headerAt=pos;
        extra+=data.length;
    }
    void track(bool video,uint64_t created,unsigned w,unsigned h,
               const uint8_t *sps,unsigned ns,const uint8_t *pps,unsigned np) {
        const unsigned before=extra, scale=video?90000:48000;
        const uint64_t duration=video?lastTick+lastStep:samples;
        const unsigned trak=box("trak"), tkhd=box("tkhd");
        u32(0x01000003); u64(created); u64(created); u32(video?1:2);
        u32(0); u64((duration*1000+scale-1)/scale); zero(8); zero(4);
        u16(video?0:256); u16(0); matrix();
        u32(video?w<<16:0); u32(video?h<<16:0); end(tkhd,before);
        const unsigned mdia=box("mdia"), mdhd=box("mdhd");
        times(created,scale,duration); u16(0x55c4); u16(0); end(mdhd,before);
        const unsigned handler=box("hdlr");
        zero(8); bytes(video?"vide":"soun",4); zero(12); bytes(video?"Video":"Audio",6); end(handler,before);
        const unsigned minf=box("minf"), media=box(video?"vmhd":"smhd");
        u32(video?1:0); zero(video?8:4); end(media,before);
        const unsigned dinf=box("dinf"), dref=box("dref");
        u32(0); u32(1);
        const unsigned url=box("url ");
        u32(1); end(url,before); end(dref,before); end(dinf,before);
        const unsigned stbl=box("stbl"), stsd=box("stsd");
        u32(0); u32(1);
        const unsigned entry=box(video?"avc1":"sowt");
        zero(6); u16(1);
        if(video) {
            zero(16); u16(w); u16(h); u32(72<<16); u32(72<<16); u32(0);
            u16(1); zero(32); u16(24); u16(65535);
            const unsigned avcc=box("avcC");
            u8(1); bytes(sps+1,3); u8(255); u8(225); u16(ns); bytes(sps,ns);
            u8(1); u16(np); bytes(pps,np); end(avcc,before);
        } else {
            zero(8); u16(2); u16(16); zero(4); u32(48000u<<16);
            // QuickTime signed little-endian PCM with an explicit stereo layout.
            const unsigned channels=box("chan");
            u32(0); u32((101u<<16)|2); zero(8); end(channels,before);
        }
        end(entry,before); end(stsd,before);
        if(video) {
            table("stts",timing,8);
            table("stss",keys,4);
            u32(28); bytes("stsc",4); u32(0); u32(1); u32(1); u32(1); u32(1);
            table("stsz",sizes,4,true);
            table("stco",videoOffsets,4);
        } else {
            // Each stereo pair is a four-byte sample at 48 kHz.
            u32(24); bytes("stts",4); u32(0); u32(1); u32(samples); u32(1);
            table("stsc",audioChunks,12);
            u32(20); bytes("stsz",4); u32(0); u32(4); u32(samples);
            table("stco",audioOffsets,4);
        }
        end(stbl,before); end(minf,before); end(mdia,before); end(trak,before);
    }
    template<class File>
    bool duration(File& sink,uint32_t ticks) {
        if(run && ticks!=delta) {
            if(!timing.add(sink,run) || !timing.add(sink,delta)) return false;
            run=0;
        }
        delta=ticks; ++run;
        return true;
    }
    // In mdat, alongside the full index pages. Only the six unfinished
    // tails need copying, once per ordinary SD sync. Integers are LE.
    struct Checkpoint {
        uint64_t tick,samples,ms,created;
        uint32_t at,frames,chunks,lastChunk,run,delta,step,videoBytes,w,h,ns,np,part;
        char id[32];
        struct Tail { uint32_t previous,used,length; } tails[6];
        uint32_t reserved;
    };
    static_assert(sizeof(Checkpoint)==192);
    template<class F> bool visit(F f) {
        return f(timing) && f(sizes) && f(videoOffsets) && f(audioOffsets) && f(audioChunks) && f(keys);
    }
    static uint32_t sum(uint32_t hash,const void* src,unsigned n) {
        auto p=static_cast<const uint8_t*>(src);
        while(n--) hash=(hash^*p++)*16777619u;
        return hash;
    }
public:
    static constexpr char Marker[]="ORIDX01";
    struct Trailer { char marker[8]; uint32_t bytes,hash; };
    static constexpr unsigned MaxJournal=16*1024;
    struct Resume {
        unsigned width,height,ns,np;
        uint8_t sps[256],pps[256];
        uint64_t ms,created;
    };
    template<class File>
    bool checkpoint(File& sink,uint64_t ms,unsigned w,unsigned h,const uint8_t *sps,unsigned ns,
                    const uint8_t *pps,unsigned np,const uint8_t (&id)[16],uint32_t part) {
        if(!frames || sink.position()>UINT32_MAX) return true;
        Checkpoint c{lastTick,samples,ms,sink.startTime.posix,uint32_t(sink.position()),
            frames,chunks,lastChunk,run,delta,lastStep,videoBytes,w,h,ns,np,part,{},{},0};
        omnirec::dates::idHex(c.id,id);
        unsigned i=0;
        visit([&](const auto& page) {
            c.tails[i++]={page.previous,page.used,page.length};
            return true;
        });
        Trailer end{{},0,2166136261u};
        std::memcpy(end.marker,Marker,sizeof Marker);
        auto write=[&](const void *p,unsigned n) {
            end.bytes+=n;
            end.hash=sum(end.hash,p,n);
            return !n || sink.append(p,n);
        };
        return write(&c,sizeof c) && write(sps,ns) && write(pps,np) &&
            visit([&](const auto& page){ return write(page.data+4,page.used); }) &&
            sink.append(&end,sizeof end);
    }
    // Called on a fresh writer by the overlay. Never accept a partial trailer,
    // a checkpoint from another part, or a link outside the copied prefix.
    bool restore(const uint8_t *body,const Trailer& end,uint64_t at,
                 const omnirec::dates::Metadata& meta,Resume& r) {
        if(std::memcmp(end.marker,Marker,sizeof Marker) || end.bytes<sizeof(Checkpoint) ||
           end.bytes>MaxJournal || sum(2166136261u,body,end.bytes)!=end.hash) return false;
        Checkpoint c;
        std::memcpy(&c,body,sizeof c);
        if(at!=c.at || at<omnirec::dates::Payload+sizeof(omnirec::dates::Journal) ||
           c.part!=meta.part || std::memcmp(c.id,meta.id,32) ||
           !c.frames || c.frames>at/5 || c.run>=c.frames || c.tick>UINT32_MAX*90ULL ||
           !c.ms || c.ms>UINT32_MAX || !c.w || !c.h || c.w>1920 || c.h>1088 ||
           c.ns<4 || c.ns>256 || !c.np || c.np>256 || sizeof c+c.ns+c.np>end.bytes ||
           (c.step!=1500 && c.step!=3000) || c.samples>at/4 ||
           c.videoBytes+c.samples*4>at || c.chunks>c.samples ||
           (c.chunks==0)!=(c.samples==0)) return false;
        auto p=body+sizeof c;
        if((p[0]&31)!=7 || (p[c.ns]&31)!=8) return false;
        std::memcpy(r.sps,p,c.ns); p+=c.ns;
        std::memcpy(r.pps,p,c.np); p+=c.np;
        unsigned i=0;
        if(!visit([&](auto& page) {
            const auto& t=c.tails[i++];
            const unsigned cap=sizeof(page.data)-4;
            if(t.used>cap || t.used%4 || t.length<t.used || t.length>at ||
               (t.length-t.used)%cap || (t.length>t.used)!=bool(t.previous) ||
               (t.previous && uint64_t(t.previous)+cap+4>at) || (p-body)+t.used>end.bytes) return false;
            page.previous=t.previous; page.used=t.used; page.length=t.length;
            std::memcpy(page.data+4,p,t.used); p+=t.used;
            return true;
        }) || p!=body+end.bytes || sizes.length!=c.frames*4 || videoOffsets.length!=sizes.length ||
            !keys.length || keys.length>sizes.length || timing.length%8 || timing.length>8ULL*c.frames ||
            audioOffsets.length!=4*c.chunks || audioChunks.length%12 ||
            bool(audioChunks.length)!=bool(c.chunks) || audioChunks.length>12ULL*c.chunks) return false;
        mdat=omnirec::dates::Payload-8;
        frames=c.frames; chunks=c.chunks; run=c.run; delta=c.delta; lastStep=c.step;
        videoBytes=c.videoBytes; lastTick=c.tick; samples=c.samples;
        r.width=c.w; r.height=c.h; r.ns=c.ns; r.np=c.np; r.ms=c.ms; r.created=c.created;
        return true;
    }
    template<class File>
    bool start(File& sink,bool audio,const uint8_t (&id)[16],unsigned part) {
        using namespace omnirec::dates;
        timing.reset(); sizes.reset(); keys.reset(); videoOffsets.reset();
        audioOffsets.reset(); audioChunks.reset();
        pos=extra=frames=chunks=lastChunk=run=delta=lastStep=0;
        lastTick=samples=videoBytes=0;
        withAudio=audio;
        const unsigned brand=box("ftyp");
        bytes("isom",4); u32(512); bytes("isomiso2avc1mp41",16); end(brand);
        const unsigned uuid=box("uuid");
        char hex[32]; idHex(hex,id);
        bytes(Mp4Id,16); bytes(hex,32); u32(part); bytes(sink.startTime.iso,Size);
        if(pos!=Mp4End) return false;
        zero(Size+8); end(uuid);
        mdat=box("mdat");
        return sink.append(buf,pos);
    }
    template<class File>
    bool packet(File& sink,bool video,bool key,uint64_t time,unsigned rate,const void *p,unsigned n) {
        if(!n || sink.position()>UINT32_MAX) return false;
        const uint32_t at=sink.position();
        if(video) {
            // Derive each sample's duration from the following timestamp.
            // Only the last frame has no successor.
            auto tick=(time*9+50)/100;
            if(frames && tick<=lastTick) tick=lastTick+1;
            if(!rate || tick-lastTick>UINT32_MAX || (!frames && (!key || tick))) return false;
            uint8_t len[4]; put32(len,n);
            if(!sink.append(len,4) || !sink.append(p,n)) return false;
            if(frames && !duration(sink,tick-lastTick)) return false;
            lastTick=tick; lastStep=90000/rate;
            ++frames;
            videoBytes+=n+4;
            return sizes.add(sink,n+4) && videoOffsets.add(sink,at) && (!key || keys.add(sink,frames));
        }
        if(!withAudio || time!=samples || n%4 || samples+n/4>UINT32_MAX) return false;
        if(!sink.append(p,n) || !audioOffsets.add(sink,at)) return false;
        ++chunks;
        if(n/4!=lastChunk) {
            lastChunk=n/4;
            if(!audioChunks.add(sink,chunks) || !audioChunks.add(sink,lastChunk) ||
               !audioChunks.add(sink,1)) return false;
        }
        samples+=n/4;
        return true;
    }
    template<class File>
    bool finish(File& sink,const omnirec::dates::Stamp& stop,uint64_t ms,unsigned w,unsigned h,
                const uint8_t *sps,unsigned ns,const uint8_t *pps,unsigned np) {
        if(!frames || ns<4 || !np || !duration(sink,lastStep) ||
           !timing.add(sink,run) || !timing.add(sink,delta)) return false;
        const auto mediaEnd=sink.position();
        const uint64_t created=sink.startTime.posix?sink.startTime.posix+2082844800ULL:0;
        pos=extra=0;
        const unsigned moov=box("moov"), mvhd=box("mvhd");
        const uint64_t videoMs=((lastTick+lastStep)*1000+89999)/90000;
        times(created,1000,std::max<uint64_t>(videoMs,(samples+47)/48));
        u32(65536); u16(256); zero(10); matrix(); zero(24);
        u32(samples?3:2); end(mvhd);
        // A fixed-size child after mvhd allows details to read the counters in one seek.
        const unsigned stats=box("uuid");
        bytes(omnirec::media::BoxId,16);
        const omnirec::media::Packed packed({frames,videoBytes,uint32_t(samples*4),
            ((lastTick+lastStep)*100+4)/9,w,h,sps[1],90000/lastStep});
        bytes(packed.data,sizeof packed.data);
        end(stats);
        track(true,created,w,h,sps,ns,pps,np);
        if(samples) track(false,created,w,h,sps,ns,pps,np);
        end(moov);
        const uint64_t total=mediaEnd+pos+extra;
        if(pos>sizeof buf || total>UINT32_MAX || !sink.beginIndex(total)) return false;
        unsigned cursor=0;
        uint64_t out=mediaEnd;
        auto emit=[&](const auto& page) {
            const auto n=page.headerAt-cursor;
            if(page.headerAt>pos || page.headerAt<cursor || !sink.indexWrite(out,buf+cursor,n) ||
               !page.emit(sink,out+n,mediaEnd)) return false;
            cursor=page.headerAt;
            out+=n+page.length;
            return true;
        };
        if(!emit(timing) || !emit(keys) || !emit(sizes) || !emit(videoOffsets) ||
           (samples && (!emit(audioChunks) || !emit(audioOffsets))) || cursor!=pos || out!=total) return false;
        pos=0; bytes(stop.iso,omnirec::dates::Size); u64(ms);
        u32(mediaEnd-mdat);
        return sink.indexWrite(omnirec::dates::Mp4End,buf,pos);
    }
};
}
