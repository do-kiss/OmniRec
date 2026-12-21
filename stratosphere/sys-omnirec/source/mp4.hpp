#pragma once
#include "timestamps.hpp"

namespace nxrec {
// Fragmented ISO BMFF. Only headers are buffered here, never media or a
// per-frame index. Each fragment addresses its own immediately following mdat.
class Mp4Writer {
    uint8_t buf[2048]{};
    unsigned pos{},sequence{};
    uint64_t nextTick{};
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
    void end(unsigned at) {
        const unsigned stop=pos;
        pos=at; u32(stop-at); pos=stop;
    }
    void matrix() {
        u32(65536); zero(12); u32(65536); zero(12); u32(1u<<30);
    }
    void times(uint64_t created,unsigned scale) {
        u32(1u<<24); u64(created); u64(created); u32(scale); u64(0);
    }
    void track(bool video,uint64_t created,unsigned w,unsigned h,
               const uint8_t *sps,unsigned ns,const uint8_t *pps,unsigned np) {
        const unsigned trak=box("trak"), tkhd=box("tkhd");
        u32(0x01000003); u64(created); u64(created); u32(video?1:2);
        zero(20); zero(4); u16(video?0:256); u16(0); matrix();
        u32(video?w<<16:0); u32(video?h<<16:0); end(tkhd);
        const unsigned mdia=box("mdia"), mdhd=box("mdhd");
        times(created,video?90000:48000); u16(0x55c4); u16(0); end(mdhd);
        const unsigned handler=box("hdlr");
        zero(8); bytes(video?"vide":"soun",4); zero(12); bytes(video?"Video":"Audio",6); end(handler);
        const unsigned minf=box("minf"), media=box(video?"vmhd":"smhd");
        u32(video?1:0); zero(video?8:4); end(media);
        const unsigned dinf=box("dinf"), dref=box("dref");
        u32(0); u32(1);
        const unsigned url=box("url ");
        u32(1); end(url); end(dref); end(dinf);
        const unsigned stbl=box("stbl"), stsd=box("stsd");
        u32(0); u32(1);
        const unsigned entry=box(video?"avc1":"ipcm");
        zero(6); u16(1);
        if(video) {
            zero(16); u16(w); u16(h); u32(72<<16); u32(72<<16); u32(0);
            u16(1); zero(32); u16(24); u16(65535);
            const unsigned avcc=box("avcC");
            u8(1); bytes(sps+1,3); u8(255); u8(225); u16(ns); bytes(sps,ns);
            u8(1); u16(np); bytes(pps,np); end(avcc);
        } else {
            zero(8); u16(2); u16(16); zero(4); u32(48000u<<16);
            const unsigned channels=box("chnl");
            u32(0); u8(1); u8(2); zero(8); end(channels);
            const unsigned pcm=box("pcmC");
            u32(0); u8(1); u8(16); end(pcm);
        }
        end(entry); end(stsd);
        const char* tables[]={"stts","stsc","stsz","stco"};
        for(unsigned i=0;i<4;i++) {
            const unsigned table=box(tables[i]);
            zero(i==2?12:8); end(table);
        }
        end(stbl); end(minf); end(mdia); end(trak);
    }
public:
    template<class File>
    bool start(File& sink,unsigned w,unsigned h,bool audio,const uint8_t *sps,unsigned ns,
               const uint8_t *pps,unsigned np,const uint8_t (&id)[16],unsigned part) {
        using namespace omnirec::dates;
        if(ns<4 || !np) return false;
        pos=sequence=0; nextTick=0;
        const unsigned brand=box("ftyp");
        bytes("iso6",4); u32(1); bytes("iso6isommp41",12); end(brand);
        const unsigned uuid=box("uuid");
        char hex[32]; idHex(hex,id);
        bytes(Mp4Id,16); bytes(hex,32); u32(part); bytes(sink.startTime.iso,Size);
        if(pos!=Mp4End) return false;
        zero(Size+8); end(uuid);
        const uint64_t created=sink.startTime.posix?sink.startTime.posix+2082844800ULL:0;
        const unsigned moov=box("moov"), mvhd=box("mvhd");
        times(created,1000); u32(65536); u16(256); zero(10); matrix(); zero(24);
        u32(audio?3:2); end(mvhd);
        const unsigned tracks=audio?2:1;
        for(unsigned i=1;i<=tracks;i++) track(i==1,created,w,h,sps,ns,pps,np);
        const unsigned mvex=box("mvex");
        for(unsigned i=1;i<=tracks;i++) {
            const unsigned trex=box("trex");
            u32(0); u32(i); u32(1); zero(12); end(trex);
        }
        end(mvex); end(moov);
        return pos<=sizeof buf && sink.append(buf,pos);
    }
    template<class File>
    bool packet(File& sink,bool video,bool key,uint64_t time,unsigned rate,const void *p,unsigned n) {
        if(video) {
            time=(time*9+50)/100;
            if(time<nextTick) time=nextTick;
            nextTick=time+1;
        }
        pos=0;
        const unsigned size=n+(video?4:0);
        const unsigned moof=box("moof"), mfhd=box("mfhd");
        u32(0); u32(++sequence); end(mfhd);
        const unsigned traf=box("traf"), tfhd=box("tfhd");
        u32(0x20038); u32(video?1:2); u32(video?90000/rate:n/4); u32(size);
        u32(key?0x02000000:0x01010000); end(tfhd);
        const unsigned tfdt=box("tfdt");
        u32(1u<<24); u64(time); end(tfdt);
        const unsigned trun=box("trun");
        u32(1); u32(1); u32(pos+12); end(trun); end(traf); end(moof);
        u32(8+size); bytes("mdat",4);
        if(video) u32(n);
        return pos<=sizeof buf && sink.append(buf,pos) && sink.append(p,n);
    }
    template<class File>
    bool finish(File& sink,const omnirec::dates::Stamp& stop,uint64_t ms) {
        pos=0; bytes(stop.iso,omnirec::dates::Size); u64(ms);
        return sink.patchEnd(omnirec::dates::Mp4End,buf,pos);
    }
};
}
