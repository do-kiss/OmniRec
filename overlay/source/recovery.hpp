#pragma once
#include "media_details.hpp"
#include "mkv_index.hpp"
#include "../../sysmodules/sys-omnirec/source/mp4.hpp"

namespace omnirec::recovery {
// On-demand only. One bounded SD transfer per UI update. No new thread,
// sidecar or extra media pass. The source is always opened read-only.
enum class Result { Working, Saved, Invalid, LowSpace };
using history::be32;
using Writer=nxrec::Mp4Writer;
struct Job {
    dates::Metadata meta{};
    matroska::MkvIndex index{};
    media::Reader reader;
    Writer mux{};
    Writer::Resume params{};
    uint64_t limit=0,search=0,cursor=0,copied=0;
    unsigned idAt=0,statsAt=0;
    bool mp4=false;
    unsigned percent() const { return limit?unsigned(100*copied/limit):0; }

    template<class File>
    bool begin(File& f,const history::Part& part) {
        limit=part.bytes;
        const size_t n=std::min<uint64_t>(limit,1536);
        auto p=f.buffer;
        if(limit>UINT32_MAX || !f.read(0,p,n) || !dates::inspect(p,n,meta) ||
           !meta.interrupted || part.group!=meta.id || part.number!=meta.part) return false;
        mp4=!std::memcmp(p+4,"ftyp",4);
        if(mp4) {
            search=limit;
            idAt=dates::Mp4BrandSize+24;
            return true;
        }
        if(!reader.step(f,part) || !(cursor=reader.firstCluster())) return false;
        auto& info=reader.info;
        if(!info.width || info.width>1920 || !info.height || info.height>1088 ||
           (info.target!=30 && info.target!=60)) return false;
        index.base=20+(be32(p+4)&0xffffff);
        index.stride=1;
        auto next=[&](unsigned from) { return from+8+(be32(p+from+4)&0xffffff); };
        // dates::inspect verified all three EBML elements and their lengths.
        const auto tracks=next(index.base+dates::SeekBytes);
        const auto tags=next(tracks);
        index.tracks=tracks-index.base;
        index.tags=tags-index.base;
        idAt=tags+dates::Base+dates::IdSize-32;
        if(cursor==tags+dates::Total+media::TagSize) statsAt=tags+dates::Total;
        else if(cursor!=tags+dates::Total) return false;
        return true;
    }
    template<class File>
    Result findCheckpoint(File& f) {
        // Include the preceding 16 KiB so a split checkpoint is seen in full.
        constexpr auto overlap=Writer::MaxJournal+sizeof(Writer::Trailer)-1;
        static_assert(sizeof(f.buffer)>overlap);
        const auto start=search>sizeof(f.buffer)?search-sizeof(f.buffer):0;
        if(!f.read(start,f.buffer,search-start)) return Result::Invalid;
        for(size_t i=search-start;i>=sizeof(Writer::Trailer);--i) {
            auto p=f.buffer+i-sizeof(Writer::Trailer);
            if(*p!='O' || std::memcmp(p,Writer::Marker,sizeof Writer::Marker)) continue;
            Writer::Trailer end;
            std::memcpy(&end,p,sizeof end);
            if(end.bytes>size_t(p-f.buffer)) continue;
            const auto at=start+(p-f.buffer)-end.bytes;
            if(mux.restore(p-end.bytes,end,at,meta,params)) {
                limit=at; search=0;
                f.startTime.posix=params.created;
                return Result::Working;
            }
        }
        if(!start) return Result::Invalid;
        search=start+overlap;
        return Result::Working;
    }
    // A preallocated SD extent can make a torn slice look complete by
    // length alone. A single AVC NAL cannot end in a run of zero bytes.
    template<class File>
    bool cluster(File& f,const uint8_t* p,uint64_t left,bool& ioFailed) {
        const uint64_t n=8+(be32(p+4)&0xffffff);
        if(be32(p)!=0x1f43b675 || p[4]!=0x10 || n<=26 || cursor+n>limit ||
           p[8]!=0xe7 || be32(p+9)!=0x10000004 || p[17]!=0xa3 ||
           be32(p+18)!=0x10000000+n-22) return false;
        const auto ms=int64_t(be32(p+13))+int16_t(media::be16(p+23));
        if(ms<0 || ms>UINT32_MAX) return false;
        auto& s=reader.info;
        if(p[22]==0x81) {
            const bool key=p[25]==0x80;
            if(n<=30 || be32(p+26)!=n-30 || (p[25] && !key) || (p[30]&31)!=(key?5:1) ||
               (!s.frames && (!key || ms))) return false;
            if(n>=46) {
                uint8_t last[16];
                if(n>left && !f.read(cursor+n-sizeof last,last,sizeof last)) {
                    ioFailed=true;
                    return false;
                }
                const auto* tail=n>left?last:p+n-sizeof last;
                if(!tail[15] && std::all_of(tail,tail+16,[](uint8_t b){return b==0;})) return false;
            }
            if(key) index.key(ms,cursor);
            ++s.frames;
            s.videoBytes+=n-26;
            s.videoUs=ms*1000+1000000/s.target;
        } else if(p[22]==0x82 && s.frames && s.channels==2 && (n-26)%4==0) {
            s.audioBytes+=n-26;
        } else return false;
        cursor+=n;
        return true;
    }
    template<class File>
    Result step(File& f,const char (&newId)[32]) {
        if(search) return findCheckpoint(f);
        if(!copied && !f.space(limit)) return Result::LowSpace;
        auto n=std::min<uint64_t>(sizeof(f.buffer),limit-copied);
        if(!n || !f.read(copied,f.buffer,n)) return Result::Invalid;
        if(!mp4) {
            while(cursor<copied+n) {
                // Do not advance into a torn final block or preallocated space.
                auto left=copied+n-cursor;
                if(left<31 && copied+n<limit) { n-=left; break; }
                bool ioFailed=false;
                if(left<26 || (left<31 && f.buffer[cursor-copied+22]==0x81) ||
                   !cluster(f,f.buffer+(cursor-copied),left,ioFailed)) {
                    if(ioFailed) return Result::Invalid;
                    limit=cursor;
                    n=limit-copied;
                    break;
                }
            }
        }
        if(!copied) {
            if(n<idAt+32) return Result::Invalid;
            std::memcpy(f.buffer+idAt,newId,32);
        }
        if(n && !f.append(f.buffer,n)) return Result::Invalid;
        copied+=n;
        if(copied<limit) return Result::Working;
        if(mp4) {
            // The actual wall-clock stop time is unknown. Keep the end slot empty.
            if(!mux.finish(f,{},params.ms,params.width,params.height,
                           params.sps,params.ns,params.pps,params.np)) return Result::Invalid;
        } else {
            auto& s=reader.info;
            auto ms=std::max<uint64_t>((s.videoUs+500)/1000,(s.audioBytes+96ULL)/192);
            if(!s.frames || !index.finish(&f,ms)) return Result::Invalid;
            if(statsAt) {
                uint8_t tag[media::TagSize];
                s.hz=48000; s.bits=16; s.channels=2;
                media::writeTag(tag,s);
                if(!f.patchEnd(statsAt,tag,sizeof tag)) return Result::Invalid;
            }
        }
        return Result::Saved;
    }
};
}
