#pragma once
#include "history.hpp"
#include "media_stats.hpp"

namespace omnirec::media {
using history::be32;
inline uint64_t be64(const uint8_t* p) { return (uint64_t(be32(p))<<32)|be32(p+4); }
inline unsigned be16(const uint8_t* p) { return unsigned(p[0])*256+p[1]; }

// Read only OmniRec parts already identified by the catalog. A step handles
// one old MKV cluster header or one page of MP4 sample sizes, never a frame.
class Reader {
    enum Phase { Header, Sizes, Clusters, Complete } phase=Header;
    uint64_t cursor=0,limit=0;
    uint32_t left=0;
    uint8_t buf[4096];
    bool unpack(const uint8_t* p) {
        info={be32(p),be32(p+4),be32(p+8),be64(p+12),be16(p+20),be16(p+22),p[24],p[25],be16(p+26),p[28],p[29]};
        phase=Complete;
        return info.hz && info.channels && info.bits && info.width && info.width<=1920 && info.height && info.height<=1088 &&
            info.frames && info.videoUs && info.videoUs<=UINT32_MAX*1000ULL &&
            uint64_t(info.frames)*5<=info.videoBytes && !(info.audioBytes%4) &&
            uint64_t(info.videoBytes)+info.audioBytes<=limit;
    }
    bool mkv(size_t n) {
        // TrackEntry is in the bounded header. Skip AVC private data by length.
        const auto* end=buf+n;
        auto locate=[&](const uint8_t* start,const char* key,unsigned len) {
            return std::search(start,end,(const uint8_t*)key,(const uint8_t*)key+len);
        };
        const uint8_t* t=locate(buf,"\x16\x54\xae\x6b\x10",5);
        if(end-t<8 || t[4]!=0x10) return false;
        const unsigned size=be32(t+4)&0xffffff;
        if(size>size_t(end-t-8)) return false;
        const auto* tags=t+8+size;
        if(end-tags<dates::Total || be32(tags)!=0x1254c367) return false;
        cursor=tags-buf+6+tags[5];
        if(cursor>n || cursor>=limit) return false;
        if(tags[5]+6==dates::Total+TagSize) {
            const auto* ext=tags+dates::Total;
            if(ext[0]!=0xec) {
                if(std::memcmp(ext+6,TagName,sizeof(TagName)-1)) return false;
                return unpack(ext+TagSize-sizeof(Packed));
            }
        }
        const auto* period=locate(t,"\x23\xe3\x83\x10\0\0\4",7);
        const auto* avc=locate(t,"\x63\xa2\x10",3);
        if(period>=tags || tags-period<11 || avc>=tags || tags-avc<10) return false;
        const unsigned len=be32(avc+2)&0xffffff;
        if(len<4 || len+6+23>size_t(tags-avc)) return false;
        const auto* video=avc+6+len;
        if(video[0]!=0xe0 || video[5]!=0xb0 || video[14]!=0xba) return false;
        info.width=be32(video+10); info.height=be32(video+19);
        info.profile=avc[7];
        const auto ns=be32(period+7);
        if(!ns || !info.width || !info.height) return false;
        info.target=(1000000000ULL+ns/2)/ns;
        // Legacy writers advertised audio even on video-only recordings.
        // Only counted PCM blocks below determine whether to show it.
        info.hz=info.channels=info.bits=0;
        const auto* pcm=locate(video+23,"A_PCM/INT/LIT",13);
        if(pcm<tags && tags-pcm>=46) {
            const auto* audio=pcm+18;
            if(audio[0]==0xb5 && audio[9]==0x9f && audio[18]==0x62 && audio[19]==0x64) {
                auto word=be32(audio+5);
                float hz;
                std::memcpy(&hz,&word,sizeof hz);
                if(hz>=8000 && hz<=192000) info.hz=unsigned(hz);
                info.channels=be32(audio+14);
                info.bits=be32(audio+24);
            }
        }
        phase=Clusters;
        return info.target>0 && info.target<=120;
    }
    template<class File>
    bool mp4(File& file,size_t n) {
        // Locate moov by skipping mdat, then skip whole tables by their box sizes.
        uint64_t pos=buf[3]+118;
        if(pos+8>n) return false;
        if(!std::memcmp(buf+pos+4,"mdat",4)) pos+=be32(buf+pos);
        uint64_t base=0,edge=0;
        auto box=[&](uint64_t at,const char* name,unsigned need)->const uint8_t* {
            if(at+need>limit || need>sizeof buf) return nullptr;
            if(at<base || at+need>edge) {
                base=at; edge=std::min<uint64_t>(limit,at+sizeof buf);
                if(!file.read(at,buf,edge-at)) return nullptr;
            }
            const auto* p=buf+(at-base);
            return !std::memcmp(p+4,name,4) && be32(p)>=need && at+be32(p)<=limit?p:nullptr;
        };
        auto take=[&](const char* type,unsigned need=8,bool descend=false)->const uint8_t* {
            auto p=box(pos,type,need);
            if(p) pos+=descend?8:be32(p);
            return p;
        };
        if(!take("moov",8,true) || !take("mvhd")) return false;
        if(auto p=box(pos,"uuid",BoxSize)) {
            if(std::memcmp(p+8,BoxId,16)) return false;
            return unpack(p+24);
        }
        const auto* tr=take("trak",8,true);
        if(!tr) return false;
        const uint64_t trackEnd=pos-8+be32(tr);
        if(!take("tkhd") || !take("mdia",8,true)) return false;
        auto duration=[&](unsigned scale)->uint64_t {
            const auto* p=take("mdhd",44);
            if(!p || p[8]!=1 || be32(p+28)!=scale) return 0;
            const auto ticks=be64(p+32);
            return ticks<=UINT32_MAX*1000ULL?ticks:0;
        };
        info.videoUs=(duration(90000)*100+4)/9;
        if(!info.videoUs || !take("hdlr") || !take("minf",8,true) ||
           !take("vmhd") || !take("dinf") || !take("stbl",8,true)) return false;
        const auto* desc=take("stsd",112);
        if(!desc || std::memcmp(desc+20,"avc1",4) || std::memcmp(desc+106,"avcC",4)) return false;
        info.width=be16(desc+48); info.height=be16(desc+50); info.profile=desc[111];
        if(!info.width || !info.height || !take("stts") || !take("stss") || !take("stsc")) return false;
        const auto* sizes=box(pos,"stsz",20);
        if(!sizes || be32(sizes+12)) return false;
        left=info.frames=be32(sizes+16);
        if(!left || 20+uint64_t(left)*4!=be32(sizes) || pos+be32(sizes)>trackEnd) return false;
        cursor=pos+20;
        pos=trackEnd;
        if(pos<limit) {
            if(!take("trak",8,true) || !take("tkhd") || !take("mdia",8,true)) return false;
            const auto samples=duration(48000);
            if(!samples || samples>limit/4 || !take("hdlr") || !take("minf",8,true) ||
               !take("smhd") || !take("dinf") || !take("stbl",8,true)) return false;
            const auto* audio=take("stsd",52);
            if(!audio || (std::memcmp(audio+20,"ipcm",4) && std::memcmp(audio+20,"sowt",4))) return false;
            info.channels=be16(audio+40); info.bits=be16(audio+42); info.hz=be16(audio+48);
            info.audioBytes=uint32_t(samples*4);
        }
        phase=Sizes;
        return true;
    }
public:
    Stats info{};
    bool isMp4=false;
    bool done() const { return phase==Complete; }
    uint64_t firstCluster() const { return phase==Clusters?cursor:0; }
    unsigned progress() const {
        return phase==Sizes?unsigned((info.frames-left)*100ULL/info.frames):
               phase==Clusters?unsigned(cursor*100/limit):0;
    }
    void reset() { phase=Header; info={}; isMp4=false; }
    template<class File>
    bool step(File& file,const history::Part& part) {
        if(phase==Header) {
            limit=part.bytes;
            if(limit<64 || limit>UINT32_MAX) return false;
            const auto n=std::min<uint64_t>(limit,1536);
            dates::Metadata meta{};
            if(!file.read(0,buf,n) || !dates::inspect(buf,n,meta) ||
               part.group!=meta.id || part.number!=meta.part) return false;
            isMp4=!std::memcmp(buf+4,"ftyp",4);
            return isMp4?mp4(file,n):mkv(n);
        }
        if(phase==Sizes) {
            const auto count=std::min<unsigned>(left,sizeof buf/4);
            if(!file.read(cursor,buf,count*4)) return false;
            uint64_t total=info.videoBytes;
            for(unsigned i=0;i<count;i++) total+=be32(buf+4*i);
            if(total+info.audioBytes>limit) return false;
            info.videoBytes=uint32_t(total);
            cursor+=count*4; left-=count;
            if(!left) phase=Complete;
            return true;
        }
        if(phase!=Clusters || cursor+8>limit ||
           !file.read(cursor,buf,std::min<uint64_t>(26,limit-cursor))) return false;
        if(be32(buf)==0x1c53bb6b && cursor+8+(be32(buf+4)&0xffffff)==limit) {
            phase=Complete; return info.frames!=0;
        }
        const auto len=uint64_t(be32(buf+4)&0xffffff)+8;
        if(len<=26 || cursor+len>limit || be32(buf)!=0x1f43b675 || buf[4]!=0x10 ||
           buf[8]!=0xe7 || buf[17]!=0xa3 || be32(buf+18)!=0x10000000+len-22) return false;
        if(buf[22]==0x81) {
            const auto pts=int64_t(be32(buf+13))+int16_t(be16(buf+23));
            if(pts<0) return false;
            ++info.frames;
            info.videoBytes+=len-26;
            info.videoUs=pts*1000+1000000/info.target;
        } else if(buf[22]==0x82 && (len-26)%4==0) info.audioBytes+=len-26;
        else return false;
        cursor+=len;
        if(cursor==limit) { phase=Complete; return info.frames!=0; }
        return true;
    }
};
struct Summary {
    uint64_t frames{},videoUs{},videoBytes{},audioBytes{},mediaUs{};
    unsigned hz{},bits{},channels{};
    bool mixedAudio=false;
    unsigned parts{},width{},height{},profile{},target{},audioParts{};
    bool mp4{},mixedFormat{},mixedResolution{},mixedProfile{},mixedTarget{};
    void add(const Stats& s,bool isMp4) {
        if(!parts) {
            mp4=isMp4; width=s.width; height=s.height; profile=s.profile; target=s.target;
        }
        mixedFormat|=mp4!=isMp4;
        mixedResolution|=width!=s.width || height!=s.height;
        mixedProfile|=profile!=s.profile;
        mixedTarget|=target!=s.target;
        ++parts;
        uint64_t audioUs=0;
        if(s.audioBytes) {
            if(!audioParts) { hz=s.hz; bits=s.bits; channels=s.channels; }
            mixedAudio|=hz!=s.hz || bits!=s.bits || channels!=s.channels || !s.hz || !s.bits || !s.channels;
            ++audioParts;
            const auto bps=uint64_t(s.hz)*s.channels*s.bits;
            if(bps) audioUs=s.audioBytes*8000000ULL/bps;
        }
        mediaUs+=std::max(audioUs,s.videoUs);
        frames+=s.frames; videoUs+=s.videoUs; videoBytes+=s.videoBytes; audioBytes+=s.audioBytes;
    }
    double fps() const { return videoUs?frames*1e6/videoUs:0; }
    double mbps() const { return videoUs?videoBytes*8.0/videoUs:0; }
};
}
