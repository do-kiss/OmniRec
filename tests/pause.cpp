// Run the real pause gate and muxer against a deterministic clock and disk.
#include <atomic>
#include <cassert>
#include <cinttypes>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>
#include "features.hpp"
#include "feedback_events.hpp"
#include "timestamps.hpp"
#include "mp4_sink.hpp"
using u8=uint8_t;
using u64=uint64_t;
using u32=uint32_t;
u64 now=10000000;
u64 nowMs(){return now/1000;}
u64 armGetSystemTick(){return now*1000;}
u64 armTicksToNs(u64 n){return n;}
struct Sink : IndexSink {
    u64 started{};
    omnirec::dates::Stamp startTime{};
    omnirec::dates::Stamp clockNow(){return {};}
    u32 syncs{};
    bool mp4{};
    bool open(){
        started=armGetSystemTick();
        file=fopen(mp4?"pause.mp4":"pause.mkv","w+b");
        return file;
    }
    bool patchEnd(uint64_t offset,const unsigned char *p,size_t n){return indexWrite(offset,p,n);}
    bool periodicSync(){++syncs;return fflush(file)==0;}
    bool append(const void *p,size_t size){return fwrite(p,1,size,file)==size;}
    bool close(){return fclose(file)==0;}
    uint64_t position(){return ftell(file);}
    void status(const char*){}
};
#include "recorder.hpp"
nxrec::Recorder rec;
std::mutex mutex;
std::atomic<bool> active{true},pending{},suspended{},resumeQueued{},g_tx_net{true},g_viewer_key_request{},dotWanted{};
std::atomic<u64> g_live_pid{},g_applet_target_pid{},firstFrameMs{},frozenMs{},audioSession{1},settings{},current{};
constexpr bool logging=false;
void LogLine(const char*,...){}
void CloseMenuPlane(){}
void stop(const char*){abort();}
unsigned wakes=0;
void WakeGameAudio(){++wakes;}
// Deterministic auto-clear events: a signalled wait must not advance the
// simulated clock, even when the notification arrives before the wait.
struct TimeSpan { static unsigned FromMilliSeconds(unsigned ms){return ms;} };
namespace os {
    struct Event { bool signalled=false; };
    void SignalEvent(Event* e){e->signalled=true;}
    void ClearEvent(Event* e){e->signalled=false;}
    void SleepThread(unsigned ms){now+=ms*1000;}
    bool TimedWaitEvent(Event* e,unsigned ms) {
        if(!e->signalled) {SleepThread(ms);return false;}
        ClearEvent(e);
        return true;
    }
}
os::Event commandWake,resumeWake;
#include "pause_control.inc"

int main(int argc,char** argv) {
    assert(argc==4);
    rec.recordingId[0]=0x77;
    rec.mp4=rec.sink.mp4=!strcmp(argv[1],"mp4");
    rec.rate=atoi(argv[2]);
    rec.soundEnabled=atoi(argv[3]);
    if(!rec.soundEnabled) settings=8;
    std::vector<std::vector<u8>> pictures(12);
    for(auto &p:pictures) {
        u32 n=0;
        assert(fread(&n,4,1,stdin)==1 && n<0x220000);
        p.resize(n);
        assert(fread(p.data(),1,n,stdin)==n);
    }
    auto picture=[&](unsigned i) {
        const auto& p=pictures[i];
        const nxrec::Header h{0x52544653,2,2,320,180,0,u32(p.size()),0,i};
        assert(NetSendBuffer(&h,sizeof h,0) && NetSendBuffer(p.data(),p.size(),0));
    };
    const unsigned count=48000/rec.rate;
    auto sound=[&](unsigned value,unsigned stale=0) {
        std::vector<u8> pcm((count+stale)*4,value);
        memset(pcm.data(),0xfe,stale*4);
        const nxrec::Header h{0x52544653,2,8,48000,2,0,u32(pcm.size()),0,0};
        assert(NetSendBuffer(&h,sizeof h,0) && NetSendBuffer(pcm.data(),pcm.size(),now));
    };
    const auto initial=now;
    active=false;
    waitForCommand();
    pending=true;
    waitForCommand();
    pending=false;
    active=true;
    waitForCommand();
    assert(now==initial+220000); // original 100/20/100 ms idle/countdown/live cadence
    os::SignalEvent(&commandWake);
    waitForCommand();
    assert(now==initial+220000 && !commandWake.signalled);
    namespace fb=omnirec::feedback;
    fb::profile.scenes[fb::Pause]={fb::Double,70,fb::Twice};
    fb::profile.scenes[fb::Paused]={fb::Silent,70,fb::Breathe};
    fb::profile.scenes[fb::Resume]={fb::Short,70,fb::Single};
    fb::profile.scenes[fb::Running]={fb::Silent,70,fb::Solid};
    auto expect=[&](unsigned slot,unsigned scene,unsigned loop) {
        const auto packet=fb::event.exchange(0);
        assert((packet>>60)==slot && fb::owner==slot && fb::activeLoop==loop);
        assert((packet&0xfffffff)==fb::profile.scenes[scene].pack());
        assert(((packet>>32)&0xfffffff)==fb::profile.scenes[loop].pack());
    };
    fb::owner=4;
    pauseControl(7,9);
    assert(fb::owner==4 && !fb::event);
    assert(!suspended && !limitReached(60,nowMs()+90000)); // no file yet
    for(unsigned segment=0;segment<=100;segment++) {
        const auto t=now;
        if(segment) {
            sound(0xfe);
            picture(1); // a late P frame cannot open the splice
            assert(rec.waiting && frozenMs && rec.metrics.frames==segment*12);
            assert(!fb::event && fb::activeLoop==fb::Count);
            assert(!limitReached(60,nowMs()+90000));
        }
        for(unsigned i=0;i<12;i++) {
            now=t+i*1000000ULL/rec.rate;
            if(i) sound(segment+1,segment && i==1?960:0);
            picture(i);
            assert(!rec.waiting && !frozenMs && rec.opened && rec.partIndex==1);
            if(!i) expect(segment?1:4,segment?fb::Resume:fb::Start,fb::Running);
            else assert(!fb::event);
            assert(!limitReached(60,nowMs()) && !limitReached(0,nowMs()+600000));
            if(!i) {
                const auto left=60000-segment*12000/rec.rate;
                assert(!limitReached(60,nowMs()+left-1));
                assert(limitReached(60,nowMs()+left));
            }
        }
        // Simulate an interrupted header/body pair and a quick resume while
        // the encoder still owns its source and borrowed storage ring.
        const nxrec::Header h{0x52544653,2,8,48000,2,0,4,0,0};
        assert(NetSendBuffer(&h,sizeof h,0));
        pauseControl(7,9);
        expect(9,fb::Pause,fb::Paused);
        pauseControl(7,1);
        assert(fb::owner==9 && !fb::event);
        assert(!NetClientPresent() && !GameAudioSession() && active && suspended);
        assert(fb::activeLoop==fb::Paused && !NetSendBuffer("abcd",4,now));
        const auto ms=(segment+1)*12000/rec.rate;
        assert(frozenMs==ms && rec.sink.syncs==segment+1);
        now+=segment%2?30000000:120000;
        assert(duration()==ms/1000 && !limitReached(60,nowMs()+90000));
        if(segment==100) break; // save directly from pause
        assert(!resumeWake.signalled);
        const auto resumedAt=now;
        if(segment%2) {
            // Normal resume after teardown does not need a second command wake.
            RecordingStreamEnded();
            assert(!g_tx_net && !commandWake.signalled);
            pauseControl(8,1);
        } else {
            // A fast resume must wait for teardown, then wake immediately.
            pauseControl(8,1);
            pauseControl(8,9);
            assert(suspended && resumeQueued && !NetClientPresent() && !resumeWake.signalled);
            RecordingStreamEnded();
            assert(!g_tx_net && commandWake.signalled);
            waitForCommand();
            assert(!commandWake.signalled);
            pauseControl(0,0);
        }
        const auto clear=fb::event.exchange(0);
        assert((clear>>60)==1 && fb::owner==1 && !fb::Effect::unpack(clear).enabled());
        assert(!fb::Effect::unpack(clear>>32).enabled());
        assert(!suspended && !resumeQueued && NetClientPresent() && g_viewer_key_request.exchange(false));
        assert(resumeWake.signalled);
        // Sometimes the producer is already running and misses the wait. The
        // following pause must discard that stale notification.
        if(segment%3) {
            WaitForRecordingResume(segment%2?50:25);
            assert(!resumeWake.signalled);
        }
        assert(now==resumedAt);
        assert(GameAudioSession()==(rec.soundEnabled?segment+2:0));
        assert(wakes==(rec.soundEnabled?segment+1:0));
        g_tx_net=true;
    }
    FILE *interrupted=fopen("interrupted","wb");
    const auto size=rec.sink.position();
    assert(interrupted && !fseek(rec.sink.file,0,SEEK_SET));
    char temp[16384];
    while(auto n=fread(temp,1,sizeof temp,rec.sink.file)) assert(fwrite(temp,1,n,interrupted)==n);
    assert(!fclose(interrupted) && !fseek(rec.sink.file,size,SEEK_SET));
    assert(rec.close() && rec.totalMediaMs==1212000/rec.rate);
    assert(rec.metrics.frames==1212 && !rec.metrics.gapCount && rec.partIndex==1);
    if(rec.soundEnabled) assert(rec.metrics.endDeltaMs()==0 && rec.metrics.trimmed==96000);
}
