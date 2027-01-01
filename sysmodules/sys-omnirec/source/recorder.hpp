#pragma once
#include "access_unit.hpp"
#include "mp4.hpp"
#include "timestamps.hpp"
#include <algorithm>
#include <new>

// Sink supplies open(), append(), close(), position() and status().
#define MKV_OUTPUT Sink
#define MKV_START_POSIX(f) ((f)->startTime.posix)
#define MKV_APPEND(f,p,n) ((f)->append((p),(n)))
#include "mkv.h"

namespace nxrec {
struct Recorder {
    Sink sink{};
    uint8_t recordingId[16]{};
    uint32_t partIndex{},partFrames{},videoBytes{};
    uint64_t endSlot{},totalMediaMs{},tailMs{};
    omnirec::dates::Stamp ended{};
    Header pending{};
    uint64_t origin{}, last{}, samples{};
    uint32_t width{},height{},sequence{},rate{60};
    bool opened{}, audio{}, saved{}, waiting{};
    bool splice{}, alignPCM{};
    // Only one container is active per part. Both writers own plain storage.
    static_assert(sizeof(MkvIndex)<=sizeof(Mp4Writer));
    union { Mp4Writer mux{}; MkvIndex mkv; };
    bool mp4{};
    bool soundEnabled{true};
    uint64_t lastPCM{};
    // Aggregate across file boundaries. Only completed blocks count.
    struct Metrics {
        uint64_t frames{},lastFrameUs{},gapCount{},maxGapUs{};
        uint64_t padded{},trimmed{},audioFrames{},videoSamples{};
        enum Scene : unsigned { Home, Album, Game, Transition, Count };
        Scene scene=Home;
        uint64_t padding[Count]{}, received[Count]{};
        uint64_t zeroFrames[Count]{}, longestZero[Count]{}, run{};
        Scene prior=Home;
        // Inspect stereo samples accepted by the muxer, excluding inserted padding.
        void input(const uint8_t *pcm,size_t bytes) {
            if(prior!=scene) run=0;
            prior=scene;
            received[scene]+=bytes/4;
            for(size_t i=0;i+4<=bytes;i+=4) {
                uint32_t pair;
                memcpy(&pair,pcm+i,4);
                if(pair) run=0;
                else {
                    ++zeroFrames[scene];
                    longestZero[scene]=std::max(longestZero[scene],++run);
                }
            }
        }
        void pad(uint64_t count,uint64_t timestamp) {
            run=0;
            const bool gap=frames && timestamp>=lastFrameUs+GapUs;
            padding[gap?Transition:scene]+=count;
            padded+=count;
        }
        static constexpr uint64_t GapUs=250000;
        void frame(uint64_t us,bool joining=false) {
            if(!joining && frames && us>=lastFrameUs+GapUs) {
                ++gapCount;
                maxGapUs=std::max(maxGapUs,us-lastFrameUs);
            }
            ++frames;
            lastFrameUs=us;
        }
        int64_t endDeltaMs() const {
            return (int64_t(audioFrames)-int64_t(videoSamples))/48;
        }
    } metrics{};
    uint32_t clusterTime{},checkpointEnd{};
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
        if(video && key) mkv.key(pts,sink.position());
        if(!mkv_block_at(&sink,video,key,clusterTime,-int(clusterTime-pts),p,n)) return false;
        if(video) { ++partFrames; videoBytes+=n+4; }
        return true;
    }
    uint64_t clockSamples(uint64_t us) const {
        return ((us-origin)*48+500)/1000;
    }
    bool silenceUntil(uint64_t target,uint64_t timestamp) {
        if(!soundEnabled) return true;
        static constexpr uint8_t zero[4096]={};
        while(samples<target) {
            const unsigned frames=std::min<uint64_t>(target-samples,sizeof(zero)/4);
            if(!block(false,true,samples/48,zero,frames*4)) return false;
            metrics.pad(frames,timestamp);
            samples+=frames;
        }
        return true;
    }
    // Explicit pauses cut time out of both tracks. An ordinary source change
    // still preserves its original gap. The producer is stopped by the caller.
    uint64_t nextSample() const {
        return std::max(samples,clockSamples(last)+48000/rate);
    }
    uint64_t mediaMs() const { return totalMediaMs+(nextSample()+24)/48; }
    bool checkpoint() {
        if(!opened || !mp4 || !tailMs || sink.position()==checkpointEnd) return true;
        if(!mux.checkpoint(sink,tailMs,width,height,sps,ns,pps,np,recordingId,partIndex)) return false;
        checkpointEnd=uint32_t(sink.position());
        return true;
    }
    bool suspend() {
        if(!opened) return false;
        pending={};
        waiting=splice=true;
        audio=false;
        metrics.run=0;
        // Cover the final picture once, even if the source is already muted.
        return silenceUntil(nextSample(),last);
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
        waiting=splice=alignPCM=false;
        if(!opened) return true;
        const auto stopTime=sink.clockNow();
        opened=false;
        // Cover the final video frame even if audio stopped before the file did.
        const bool padded=silenceUntil(clockSamples(last)+48000/rate,last);
        bool patched=true;
        if(padded && mp4) patched=mux.finish(sink,stopTime,tailMs,width,height,sps,ns,pps,np);
        else if(padded) {
            tailMs=std::max((last-origin+1000000/rate+500)/1000,(samples+24)/48);
            patched=mkv.finish(&sink,tailMs);
        }
        if(padded && patched && !mp4 && endSlot) {
            unsigned char tag[omnirec::dates::EndSize+omnirec::media::TagSize]{};
            omnirec::dates::Tags::finish(tag,stopTime);
            omnirec::media::writeTag(tag+omnirec::dates::EndSize,
                {partFrames,videoBytes,uint32_t(samples*4),last-origin+1000000/rate,width,height,sps[1],rate});
            patched=sink.patchEnd(endSlot,tag,sizeof tag);
        }
        if(!sink.close() || !padded || !patched) return false;
        metrics.audioFrames+=samples;
        metrics.videoSamples+=clockSamples(last)+48000/rate;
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
            if(!soundEnabled || !opened || waiting || us<origin || (us>last && us-last>1000000)) return true;
            if(h.width!=48000 || h.height!=2 || size%4) return false;
            // PCM batches carry acquisition time. Keep the physical sample count
            // continuous even in players that concatenate audio across PTS gaps.
            const uint64_t end=clockSamples(us);
            // The first ring batch can straddle the new IDR. Jitter tolerance
            // must not let pre-IDR audio move the whole resumed track forward.
            if(alignPCM) {
                if(end<=samples) { metrics.trimmed+=size/4; return true; }
                const size_t keep=std::min<uint64_t>(size/4,end-samples)*4;
                metrics.trimmed+=(size-keep)/4;
                data+=size-keep; size=keep;
                alignPCM=false;
            }
            const uint64_t start=end>size/4 ? end-size/4 : 0;
            const uint64_t slack=2400; // 50 ms arrival jitter
            if((!audio || start>samples+slack) && !silenceUntil(start,us)) return false;
            if(samples>start+slack) {
                const size_t skip=std::min<uint64_t>(samples-start,size/4)*4;
                metrics.trimmed+=skip/4;
                data+=skip; size-=skip;
                if(!size) return true;
            }
            if(!audio) { audio=true; sink.status("Recording · Audio and video"); }
            lastPCM=us;
            if(!block(false,true,samples/48,data,size)) return false;
            metrics.input(data,size);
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
        const bool joining=splice;
        if(opened && (h.width!=width || h.height!=height ||
           unit.sps.size!=ns || unit.pps.size!=np ||
           memcmp(unit.sps.data,sps,ns) || memcmp(unit.pps.data,pps,np) ||
           (unit.key && sink.position()>=3ULL*1024*1024*1024))) {
            if(!close()) return false;
            sink.status("Waiting for keyframe");
        }
        const bool opening=!opened;
        if(opening) {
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
                checkpointEnd=0;
                ::new (&mux) Mp4Writer;
                if(!mux.start(sink,soundEnabled,recordingId,partIndex) ||
                   !sink.append(omnirec::dates::Journal,sizeof omnirec::dates::Journal)) return false;
            } else {
                ::new (&mkv) MkvIndex;
                partFrames=videoBytes=0;
                if(!mkv_start_ex(&sink,width,height,rate,mkv,soundEnabled)) return false;
                omnirec::dates::Tags tags(sink.startTime,recordingId,partIndex);
                tags.reserveStats();
                if(!sink.append(tags.data,sizeof tags.data)) return false;
                endSlot=sink.position()-omnirec::dates::EndSize;
                // A valid Void until the end time and stats are patched together.
                const uint8_t slot[omnirec::media::TagSize]={0xec,0x80+omnirec::media::TagSize-2};
                if(!sink.append(slot,sizeof slot)) return false;
            }
            sink.status("Recording · Video");
        } else if(waiting || h.seq<=sequence) {
            waiting=false;
            audio=false;
            sink.status("Recording · Video");
        }
        // Do not emit hours of PCM at once after suspend. Keep regular
        // source transitions intact and remove only prolonged video outages.
        if(joining) {
            // If SPS/PPS or the size limit started a new part, its own clock
            // already starts at zero. Otherwise continue exactly at the PCM
            // boundary, including any samples already committed ahead of video.
            if(splice) {
                const auto nextUs=(nextSample()*1000+24)/48;
                if(us<nextUs) return false;
                origin=us-nextUs;
                splice=false;
            }
            alignPCM=soundEnabled;
            lastPCM=0;
        } else if(us-last>10000000) origin+=us-last-1000000/rate;
        last=us; sequence=h.seq;
        if(soundEnabled) {
            const uint64_t head=clockSamples(us);
            if(audio && us>lastPCM && us-lastPCM>150000) {
                audio=false;
                sink.status("Recording · Muted");
            }
            // Leave 80 ms for the next packet, even while the source is muted.
            if(head>3840 && !silenceUntil(head-3840,us)) return false;
        }
        if(sink.position()>=3900ULL*1024*1024 ||
           !block(true,unit.key,(us-origin)/1000,unit.slice.data,unit.slice.size)) return false;
        // Seed the first IDR without an extra flush. Later saves reuse the SD sync cadence.
        if(opening && mp4 && !checkpoint()) return false;
        metrics.frame(us,joining);
        return true;
    }
};
}
