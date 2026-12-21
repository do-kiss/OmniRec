#pragma once
#include "access_unit.hpp"
#include "mp4.hpp"
#include "timestamps.hpp"
#include <algorithm>

// Sink supplies open(), append(), close(), position() and status().
#define MKV_OUTPUT Sink
#define MKV_START_POSIX(f) ((f)->startTime.posix)
#define MKV_APPEND(f,p,n) ((f)->append((p),(n)))
#include "mkv.h"

namespace nxrec {
struct Recorder {
    Sink sink{};
    uint8_t recordingId[16]{};
    uint32_t partIndex{};
    uint64_t endSlot{},totalMediaMs{},tailMs{};
    omnirec::dates::Stamp ended{};
    Header pending{};
    uint64_t origin{}, last{}, samples{};
    uint32_t width{},height{},sequence{},rate{60};
    bool opened{}, audio{}, saved{}, waiting{};
    Mp4Writer mux{};
    bool mp4{};
    bool soundEnabled{true};
    uint64_t lastPCM{};
    uint32_t clusterTime{};
    bool block(bool video,bool key,uint32_t pts,const void *p,unsigned n) {
        if(mp4) {
            const uint64_t end=video?(last-origin+1000000/rate+500)/1000:(samples+n/4+24)/48;
            tailMs=std::max(tailMs,end);
            return mux.packet(sink,video,key,video?last-origin:samples,rate,p,n);
        }
        // A batch of audio can arrive after a picture it precedes. Keep
        // clusters ordered and express earlier PTS via the signed block offset.
        clusterTime=std::max(clusterTime,pts);
        if(clusterTime-pts>32767) return false;
        if(!mkv_block_at(&sink,video,key,clusterTime,-int(clusterTime-pts),p,n)) return false;
        tailMs=uint64_t(clusterTime)+(video?0:n/192);
        return true;
    }
    uint64_t clockSamples(uint64_t us) const {
        return ((us-origin)*48+500)/1000;
    }
    bool silenceUntil(uint64_t target) {
        if(!soundEnabled) return true;
        static constexpr uint8_t zero[4096]={};
        while(samples<target) {
            const unsigned frames=std::min<uint64_t>(target-samples,sizeof(zero)/4);
            if(!block(false,true,samples/48,zero,frames*4)) return false;
            samples+=frames;
        }
        return true;
    }
    void pauseVideo() {
        if(!opened || waiting) return;
        waiting=true;
        audio=false;
        sink.status("Switching · Waiting for video");
    }
    void checkGap(uint64_t us) {
        if(opened && us-last>2000000) pauseVideo();
    }
    bool close() {
        pending={};
        waiting=false;
        if(!opened) return true;
        const auto stopTime=sink.clockNow();
        opened=false;
        // Cover the final video frame even if audio stopped before the file did.
        const bool padded=silenceUntil(clockSamples(last)+48000/rate);
        bool patched=true;
        if(padded && mp4) patched=mux.finish(sink,stopTime,tailMs);
        else if(padded && stopTime.posix && endSlot) {
            unsigned char tag[omnirec::dates::EndSize];
            omnirec::dates::Tags::finish(tag,stopTime);
            patched=sink.patchEnd(endSlot,tag,sizeof tag);
        }
        if(!sink.close() || !padded || !patched) return false;
        ended=stopTime;
        totalMediaMs+=tailMs;
        saved=true;
        return true;
    }
    bool receive(const uint8_t *data,size_t size,uint64_t us) {
        if(!pending.length) {
            if(size!=sizeof(Header)) return false;
            Header next;
            memcpy(&next,data,size);
            if(next.magic!=0x52544653 || next.version!=2 || next.length>0x220000) return false;
            pending=next;
            return true;
        }
        const Header h=pending;
        pending={};
        if(size!=h.length) return false;
        if(h.flags&16) return true; // SFTR status sets both audio and status bits
        if(h.flags&8) {
            if(!soundEnabled || !opened || waiting || us-last>1000000) return true;
            if(h.width!=48000 || h.height!=2 || size%4) return false;
            // PCM batches end near receipt time. Keep the physical sample count
            // continuous even in players that concatenate audio across PTS gaps.
            const uint64_t end=clockSamples(us);
            const uint64_t start=end>size/4 ? end-size/4 : 0;
            const uint64_t slack=2400; // 50 ms arrival jitter
            if((!audio || start>samples+slack) && !silenceUntil(start)) return false;
            if(samples>start+slack) {
                const size_t skip=std::min<uint64_t>(samples-start,size/4)*4;
                data+=skip; size-=skip;
                if(!size) return true;
            }
            if(!audio) { audio=true; sink.status("Recording · Audio and video"); }
            lastPCM=us;
            if(!block(false,true,samples/48,data,size)) return false;
            samples+=size/4;
            return true;
        }
        if(!(h.flags&2)) return true; // viewer status
        Unit unit;
        if(!parse(data,size,unit) || !h.width || !h.height || h.width>1920 || h.height>1088) return false;
        // HOME and games restart the encoder independently. Preserve the
        // original timeline and resume only on an independently decodable IDR.
        checkGap(us);
        if(opened && h.seq<=sequence && !unit.key) pauseVideo();
        if(waiting && !unit.key) return true;
        if(opened && (h.width!=width || h.height!=height ||
           unit.sps.size!=ns || unit.pps.size!=np ||
           memcmp(unit.sps.data,sps,ns) || memcmp(unit.pps.data,pps,np) ||
           (unit.key && sink.position()>=3ULL*1024*1024*1024))) {
            if(!close()) return false;
            sink.status("Waiting for keyframe");
        }
        if(!opened) {
            if(!unit.key) return true;
            ns=unit.sps.size; np=unit.pps.size;
            memcpy(sps,unit.sps.data,ns); memcpy(pps,unit.pps.data,np);
            if(!sink.open()) return false;
            samples=lastPCM=0;
            clusterTime=0;
            origin=last=us;
            opened=true;
            audio=false;
            width=h.width; height=h.height;
            tailMs=endSlot=0;
            ++partIndex;
            if(mp4) {
                if(!mux.start(sink,width,height,soundEnabled,sps,ns,pps,np,recordingId,partIndex)) return false;
            } else {
                if(!mkv_start_ex(&sink,width,height,rate)) return false;
                const omnirec::dates::Tags tags(sink.startTime,recordingId,partIndex);
                if(!sink.append(tags.data,sizeof tags.data)) return false;
                endSlot=sink.position()-omnirec::dates::EndSize;
            }
            sink.status("Recording · Video");
        } else if(waiting || h.seq<=sequence) {
            waiting=false;
            audio=false;
            sink.status("Recording · Video");
        }
        // Do not emit hours of PCM at once after suspend. Keep regular
        // source transitions intact and remove only prolonged video outages.
        if(us-last>10000000) origin+=us-last-1000000/rate;
        last=us; sequence=h.seq;
        if(soundEnabled) {
            const uint64_t head=clockSamples(us);
            if(audio && us-lastPCM>150000) {
                audio=false;
                sink.status("Recording · Muted");
            }
            // Leave 80 ms for the next packet, even while the source is muted.
            if(head>3840 && !silenceUntil(head-3840)) return false;
        }
        return sink.position()<3900ULL*1024*1024 &&
               block(true,unit.key,(us-origin)/1000,unit.slice.data,unit.slice.size);
    }
};
}
