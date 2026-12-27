#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

// Matroska global SimpleTags. Each slot is either a complete SimpleTag or
// an equal-sized EBML Void, so closing a part never moves the media payload.
namespace omnirec::dates {
struct Stamp {
    uint64_t posix{};
    char iso[26]{};
    bool set(uint64_t seconds,int year,int month,int day,int hour,int minute,int second,int offset) {
        if(year<2000 || year>2292 || month<1 || month>12 || day<1 || day>31 ||
           hour<0 || hour>23 || minute<0 || minute>59 || second<0 || second>59 ||
           offset < -50400 || offset>50400 || seconds<946684800ULL || seconds>10193000000ULL) return false;
        const int delta=(offset<0?-offset:offset)/60;
        std::snprintf(iso,sizeof iso,"%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d",
            year,month,day,hour,minute,second,offset<0?'-':'+',delta/60,delta%60);
        posix=seconds;
        return true;
    }
};
constexpr char Start[]="OMNIREC_START", End[]="OMNIREC_END";
constexpr unsigned Size=25, StartSize=9+sizeof(Start)-1+Size, EndSize=9+sizeof(End)-1+Size;
constexpr char Id[]="OMNIREC_ID", Part[]="OMNIREC_PART";
constexpr unsigned IdSize=9+sizeof(Id)-1+32, PartSize=9+sizeof(Part)-1+10;
constexpr unsigned Base=13, Prefix=Base+IdSize+PartSize, Total=Prefix+StartSize+EndSize;
static_assert(Total<256);
inline void idHex(char (&hex)[32],const uint8_t (&id)[16]) {
    constexpr char alphabet[]="0123456789abcdef";
    for(unsigned i=0;i<16;i++) {
        hex[i*2]=alphabet[id[i]>>4]; hex[i*2+1]=alphabet[id[i]&15];
    }
}
struct Tags {
    // Two-byte EBML sizes for Tags and Tag. Targets is empty (global).
    unsigned char data[Total]={0x12,0x54,0xc3,0x67,0x40,Total-6,0x73,0x73,0x40,Total-10,0x63,0xc0,0x80};
    static void text(unsigned char* p,const char* key,unsigned n,const char* value,unsigned len) {
        p[0]=0x67; p[1]=0xc8; p[2]=0x80+6+n+len;
        p[3]=0x45; p[4]=0xa3; p[5]=0x80+n;
        std::memcpy(p+6,key,n);
        p[6+n]=0x44; p[7+n]=0x87; p[8+n]=0x80+len;
        std::memcpy(p+9+n,value,len);
    }
    static void slot(unsigned char *p,const char *key,unsigned n,const Stamp& stamp) {
        if(!stamp.posix) { p[0]=0xec; p[1]=0x80+7+n+Size; return; }
        text(p,key,n,stamp.iso,Size);
    }
    Tags(const Stamp& start,const uint8_t (&id)[16],uint32_t part) {
        char hex[32],sequence[11];
        idHex(hex,id);
        std::snprintf(sequence,sizeof sequence,"%010u",unsigned(part));
        text(data+Base,Id,sizeof(Id)-1,hex,32);
        text(data+Base+IdSize,Part,sizeof(Part)-1,sequence,10);
        slot(data+Prefix,Start,sizeof(Start)-1,start);
        slot(data+Prefix+StartSize,End,sizeof(End)-1,{});
    }
    static void finish(unsigned char *p,const Stamp& stop) { slot(p,End,sizeof(End)-1,stop); }
};
inline bool valid(const unsigned char *p) {
    constexpr char pattern[]="0000-00-00T00:00:00+00:00";
    for(unsigned i=0;i<Size;++i) {
        if(i==19) { if(p[i]!='+' && p[i]!='-') return false; }
        else if(pattern[i]=='0' ? p[i]<'0'||p[i]>'9' : p[i]!=pattern[i]) return false;
    }
    auto pair=[&](int i){return (p[i]-'0')*10+p[i+1]-'0';};
    return pair(0)>=20 && pair(5)>=1 && pair(5)<=12 && pair(8)>=1 && pair(8)<=31 &&
           pair(11)<24 && pair(14)<60 && pair(17)<60 && pair(20)<=14 && pair(23)<60;
}
// Follow OmniRec's actual EBML header/Segment/Info/Tracks boundaries.
// Never interpret a matching string in video/audio data as a date.
struct Metadata {
    char id[33]{},start[26]{},end[26]{};
    uint32_t part{};
    uint64_t durationMs{};
};
// Fixed-size uuid after ftyp. The final two fields are patched on close.
constexpr char Mp4Id[]="OmniRec-MP4-v001";
constexpr unsigned Mp4End=28+8+16+32+4+Size;
inline bool inspect(const unsigned char* p,size_t n,Metadata& out) {
    if(n>=166 && !std::memcmp(p,"\0\0\0\034ftypiso6",12)) {
        if(std::memcmp(p+28,"\0\0\0\166uuid",8) || std::memcmp(p+36,Mp4Id,16) ||
           (std::memcmp(p+150,"mdat",4) &&
            (std::memcmp(p+150,"moov",4) || std::memcmp(p+158,"mvhd",4)))) return false;
        Metadata m{};
        bool nonzero=false;
        for(unsigned i=0;i<32;i++) {
            const auto c=p[52+i];
            if(!(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
            nonzero|=c!='0';
            m.id[i]=c;
        }
        for(unsigned i=0;i<4;i++) m.part=(m.part<<8)|p[84+i];
        if(!nonzero || !m.part) return false;
        if(valid(p+88)) std::memcpy(m.start,p+88,Size);
        if(valid(p+Mp4End)) std::memcpy(m.end,p+Mp4End,Size);
        for(unsigned i=0;i<8;i++) m.durationMs=(m.durationMs<<8)|p[Mp4End+Size+i];
        if(m.durationMs>UINT32_MAX) return false;
        out=m;
        return true;
    }
    auto skip=[&](uint32_t id){
        if(n<8 || p[4]!=0x10 || p[0]!=(id>>24) || p[1]!=((id>>16)&255) ||
           p[2]!=((id>>8)&255) || p[3]!=(id&255)) return false;
        size_t len=8+(p[5]<<16)+(p[6]<<8)+p[7];
        if(len>n) return false;
        p+=len; n-=len; return true;
    };
    if(!skip(0x1a45dfa3) || n<12 || std::memcmp(p,"\x18\x53\x80\x67",4)) return false;
    p+=12; n-=12;
    const auto info=p;
    constexpr char apps[]="\x4d\x80\x10\x00\x00\x07" "OmniRec" "\x57\x41\x10\x00\x00\x07" "OmniRec";
    if(!skip(0x1549a966) || size_t(p-info)<sizeof(apps)-1+8 ||
       std::memcmp(p-(sizeof(apps)-1),apps,sizeof(apps)-1) || !skip(0x1654ae6b) || n<Total) return false;
    Stamp dummy{}; dummy.posix=1;
    constexpr uint8_t zero[16]{};
    Tags expected(dummy,zero,1);
    Tags::finish(expected.data+Prefix+StartSize,dummy);
    if(std::memcmp(p,expected.data,Base+IdSize-32) ||
       std::memcmp(p+Base+IdSize,expected.data+Base+IdSize,PartSize-10)) return false;
    Metadata meta{};
    bool nonzero=false;
    for(unsigned i=0;i<32;++i) {
        const auto c=p[Base+IdSize-32+i];
        if(!(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
        meta.id[i]=c;
        nonzero|=c!='0';
    }
    uint64_t index=0;
    for(unsigned i=Prefix-10;i<Prefix;++i) {
        if(p[i]<'0' || p[i]>'9') return false;
        index=index*10+(p[i]-'0');
    }
    if(!nonzero || !index || index>UINT32_MAX) return false;
    meta.part=uint32_t(index);
    auto date=[&](unsigned at,unsigned size,char *value) {
        if(!std::memcmp(p+at,expected.data+at,size-Size) && valid(p+at+size-Size))
            std::memcpy(value,p+at+size-Size,Size);
    };
    date(Prefix,StartSize,meta.start);
    date(Prefix+StartSize,EndSize,meta.end);
    out=meta;
    return true;
}
inline bool read(const unsigned char *p,size_t n,bool end,char (&out)[26]) {
    Metadata meta{};
    if(!inspect(p,n,meta)) return false;
    std::memcpy(out,end?meta.end:meta.start,26);
    return out[0]!=0;
}
}
