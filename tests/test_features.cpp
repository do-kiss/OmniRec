#include "menu.hpp"
#include "capture_policy.hpp"
#include "record_hold.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include "timestamps.hpp"
#include "mp4_sink.hpp"
struct Sink : IndexSink {
    omnirec::dates::Stamp startTime{};
    omnirec::dates::Stamp clockNow() { return {}; }
    bool patchEnd(uint64_t at,const unsigned char*,size_t n) { return at+n<=size && at+n<=1536; }
    unsigned files{};
    uint64_t size{}, total{};
    bool open() { ++files; size=0; return true; }
    bool append(const void*,size_t n) { size+=n; total+=n; return true; }
    uint64_t position() { return size; }
    bool close() { assert(size>0 && size<3900ULL*1024*1024); return true; }
    void status(const char*) {}
};
#include "recorder.hpp"

void controls() {
    using namespace omnirec;
    static_assert(RecordHold::durationNs==800000000);
    for(unsigned command:{1u,2u,4u}) {
        RecordHold h;
        auto sample=[&](uint64_t ms,bool pressed,bool held,unsigned mode){
            return h.update(ms*1000000,mode,pressed,held,ms*1000000);
        };
        assert(!sample(0,true,true,command));
        assert(!sample(400,false,true,command) && h.fill==.5f);
        assert(!sample(799,false,true,command));
        assert(!sample(800,false,false,command) && !h.fill);
        assert(!sample(1000,true,true,command));
        assert(sample(1800,false,true,command) && h.fill==1);
        assert(!sample(3000,false,true,command));
        assert(!sample(4000,false,false,command));
        assert(!sample(5000,true,true,command));
        assert(!sample(5800,false,true,command==1?4:command==4?2:1) && !h.fill);
        assert(!sample(6000,true,true,command));
        assert(!sample(6800,false,true,0) && !h.fill);
        assert(!sample(7800,false,true,command));
    }
    puts("Start/cancel/stop 800 ms, half fill, early release, focus loss and state changes OK");
    assert(valid(Default) && resolution(Default)==720 && fps(Default)==60 && qp(Default)==24);
    assert(countdown(Default)==3 && position(Default)==2 && capsuleStep(Default)==3);
    for(unsigned step=0;step<=6;++step) {
        const auto c=withCapsuleStep(Default,step);
        assert(valid(c) && capsuleStep(c)==step && bool(c&256)==(step==0));
    }
    assert(transparency(Default)==35 && Preferences{}.countdownAlpha==20);
    for(unsigned i=0;i<=100;i++) for(unsigned j=0;j<=100;j++) {
        const auto raw=withTransparency(Default,j);
        const auto req=updateRequest(raw,i);
        const Preferences cfg{uint32_t(req),uint32_t(req>>32)-1};
        assert(transparency(cfg.config)==j && cfg.countdownAlpha==i);
        for(unsigned k=0;k<7;k++) {
            const auto slot=withCapsule(withCapsule(raw,6),k);
            assert(valid(slot) && capsuleChoice(slot)==k && transparency(slot)==j);
        }
    }
    assert(combo("ZL + ZR + DDOWN")==UltraDefault);
    assert(combo("L+R+ddown")==masks[2] && !combo("L+unknown"));
    assert(modeOf(effective(Default,UltraDefault))==Capture);
    assert(effective(withMode(Default,1),UltraDefault)==withMode(Default,2));
    assert(effective(Default,masks[2])==Default);
    for(unsigned n=0;n<=Capture;n++) {
        const auto config=effective(0x18d|(n<<4),UltraDefault);
        assert((config&~0x70u)==0x18d && !conflicts((config>>4)&7,UltraDefault));
    }
    assert(visual(1000,3000,false,false)==12 && visual(1999,3000,false,false)==12);
    assert(visual(2000,3000,false,false)==11 && visual(2999,3000,false,false)==11);
    assert(visual(3000,3000,false,false)==4 && visual(3001,0,false,false)==0);
    assert(visual(1000,3000,false,true)==0 && visual(3100,0,true,true)==0);
    assert(visual(3200,0,true,false)==1);
    unsigned count=0;
    for(unsigned n=0;n<512;++n) if(valid(n)) {
        ++count;
        assert(qp(n)>=20 && qp(n)<=28);
        assert(fps(n)==(n&128?30:60));
    }
    assert(count==384 && !valid(6u<<11) && !valid(withMode(0,31)));
    for(unsigned raw=0;raw<2048;raw++) if(valid(raw)) {
        assert(countdown(raw)==0);
        for(unsigned sec=0;sec<=5;sec++) {
            auto v=withCountdown(raw,sec);
            assert(valid(v) && countdown(v)==sec && withCountdown(v,0)==raw);
            assert(position(v)==0 && !valid(withPosition(v,6)));
            for(unsigned slot=0;slot<6;slot++) {
                auto cfg=withPosition(v,slot);
                assert(valid(cfg) && position(cfg)==slot && withPosition(cfg,0)==v);
                assert(position(withTransparency(cfg,73))==slot);
                assert(position(withCountdown(cfg,2))==slot && position(withMode(cfg,2))==slot);
            }
            assert(!transparency(v) && !valid(withTransparency(v,101)));
            for(unsigned t=0;t<=100;t++) {
                auto cfg=withTransparency(v,t);
                assert(valid(cfg) && transparency(cfg)==t && countdown(cfg)==sec);
                assert(withTransparency(cfg,0)==v && modeOf(cfg)==modeOf(v));
                assert(transparency(effective(cfg,UltraDefault))==t);
            }
            for(unsigned i=0;i<sec*1000;i++)
                assert(visual(i,sec*1000,false,false)==10+sec-i/1000);
        }
        unsigned n=modeOf(raw);
        assert(n<KeyCount && withMode(raw,n)==raw);
        for(unsigned j=1;j<KeyCount;j++) {
            auto mask=blockedBy(masks[j]);
            auto picked=modeOf(effective(raw,UltraDefault,mask));
            assert(!conflicts(picked,UltraDefault) && !conflicts(picked,masks[j]));
            if(n==j && n!=Capture) assert(picked!=j);
        }
    }
    assert(modeOf(effective(withMode(Default,1),UltraDefault,blockedBy(masks[2])))==3);
    assert(modeOf(effective(Default,UltraDefault,~1u))==0);
    assert(conflicts(12,masks[2]) && conflicts(2,masks[12]));
    static_assert(holdMs(Default)==1500);
    const auto disabled=withHoldStep(withMode(Default,2),0);
    assert(!shortcutMode(disabled) && shortcutMode(withHoldStep(disabled,3))==2);
    assert(!valid(withHoldStep(Default,7)));
    for(unsigned step=0;step<=6;step++) {
        const auto threshold=step*500;
        for(unsigned rule=0;rule<names::Count;++rule) for(unsigned flag:{0u,names::NoPrefix}) {
            auto cfg=withNaming(withHoldStep(Default,step),rule|flag);
            assert(valid(cfg) && holdMs(cfg)==threshold && naming(cfg)==(rule|flag));
            assert(withHoldStep(withNaming(Default,rule|flag),step)==cfg);
        }
        for(unsigned mode=0;mode<KeyCount;++mode) {
            Hold h;
            const auto cfg=withHoldStep(withMode(Default,mode),step);
            assert(modeOf(cfg)==mode && shortcutMode(cfg)==(step?mode:0));
            for(unsigned press=0;press<3;++press) {
                auto t=press*5000+100;
                assert(!h.update(mode,0,false,t-100,threshold));
                assert(!h.update(mode,masks[mode],true,t,threshold));
                if(step) assert(!h.update(mode,masks[mode],true,t+threshold-1,threshold));
                assert(h.update(mode,masks[mode],true,t+threshold,threshold)==(mode!=0 && step!=0));
                assert(!h.update(mode,masks[mode],true,t+4500,threshold));
            }
        }
    }
    Hold changing;
    assert(!changing.update(Capture,0,true,0,3000));
    assert(!changing.update(Capture,0,true,1400,500));
    assert(changing.update(Capture,0,true,1900,500));
    assert(resultScene(true,true,false)==6);
    assert(resultScene(false,true,false)==7 && resultScene(true,true,true)==7);
    assert(resultScene(true,false,false)==8);
    Info i{};
    i.active=1; i.seconds=4; i.freeBytes=Reserve+60000000; i.total=5000000;
    assert(!remaining(i));
    i.seconds=5;
    assert(remaining(i)>=59 && remaining(i)<=60);
    i.freeBytes=Reserve;
    assert(!remaining(i));
    puts("Settings, hold/release, time estimate OK");
}

// Count writes without touching a physical card. Feed one video and PCM
// packet per frame, change source every minute, wrap frame indices on HOME.
void simulate(unsigned rate) {
    nxrec::Recorder r;
    r.rate=rate;
    static uint8_t video[24000]={0,0,1,0x67,0x64,0,0x20,0,0,1,0x68,0xff,0,0,1,0x65};
    static uint8_t pcm[6400]{};
    for(unsigned f=0;f<rate*3600*8;++f) {
        uint64_t us=10000000+uint64_t(f)*1000000/rate;
        auto push=[&](nxrec::Header h,uint8_t *data) {
            assert(r.receive(reinterpret_cast<uint8_t*>(&h),sizeof h,us));
            assert(r.receive(data,h.length,us));
        };
        video[15]=(f%rate==0)?0x65:0x41;
        push({0x52544653,2,2,1280,720,0,sizeof video,0,f%(rate*60)},video);
        assert(r.opened && !r.waiting);
        push({0x52544653,2,8,48000,2,0,192000/rate,0,f},pcm);
    }
    assert(r.close());
    assert(r.metrics.frames==uint64_t(rate)*8*3600 && !r.metrics.gapCount);
    assert(r.sink.files>6 && r.sink.files<17);
    printf("8h simulated %u FPS: %u segments, %llu bytes counted\n",rate,r.sink.files,(unsigned long long)r.sink.total);
}
void capturePolicy() {
    using namespace omnirec::capture;
    static_assert(!supportsFirmware(0,false) && !supportsFirmware(16,false));
    static_assert(supportsFirmware(17,false) && supportsFirmware(20,false));
    static_assert(supportsFirmware(21,false) && supportsFirmware(23,false));
    static_assert(!supportsFirmware(23,true) && !supportsFirmware(24,false));
    static_assert(IdleNs==2000000000ULL);
    static_assert(loanLimit(720,~0u,false)==30);
    static_assert(loanLimit(1080,Size720,false)==30);
    static_assert(loanLimit(1080,~0u,true)==30);
    static_assert(loanLimit(1080,Size1080,true)==42);
    static_assert(loanLimit(1080,~0u,false)==42);
    static_assert(handheldCrop(160,160,Size720,true,30000000));
    static_assert(!handheldCrop(160,161,Size720,true,30000000));
    static_assert(!handheldCrop(160,160,Size720,true,500000000));
    static_assert(!handheldCrop(160,160,Size1080,true,30000000));
    static_assert(!handheldCrop(160,160,Size720,false,30000000));
    PinRetry pin{};
    uint64_t tick=100;
    for(auto wait:{50u,250u,1000u,3000u,3000u}) {
        assert(pin.ready(tick));
        pin.fail(tick);
        tick+=uint64_t(wait)*1000000;
        assert(!pin.ready(tick-1) && pin.ready(tick));
    }
    pin.success();
    assert(!pin.consecutive && pin.ready(0));
    static_assert(returningFromAlbum(true,183,true,false));
    static_assert(!returningFromAlbum(false,182,true,false));
    static_assert(!returningFromAlbum(true,0,true,false));
    static_assert(!returningFromAlbum(true,183,false,false));
    static_assert(!returningFromAlbum(true,183,true,true));
    HomeProbe probe{};
    assert(probe.due(0,145,0));
    probe.missed(0,145,0);
    assert(!probe.due(999999999,145,0));
    assert(probe.due(1000000000,145,0));
    probe.missed(1000000000,145,0);
    assert(!probe.due(2999999999,145,0));
    assert(probe.due(1000000001,145,42));
    assert(probe.due(1000000001,146,0));
    assert(probe.due(1000000001,0,0));
    probe.missed(3000000000ull,145,0);
    assert(!probe.due(5999999999ull,145,0));
    assert(probe.due(6000000000ull,145,0));
    probe.missed(6000000000ull,145,0);
    assert(probe.due(9000000000ull,145,0));
    AlbumRecovery r{};
    assert(!r.ready(1,100,true,350));
    assert(!r.ready(1,100000099,true,350));
    assert(r.ready(1,100000100,true,350));
    assert(!r.ready(2,500000100,true,350));
    assert(!r.ready(2,750000100,false,350));
    assert(!r.ready(2,1000000100,true,350));
    assert(!r.ready(2,1250000100,true,320));
    assert(!r.ready(2,1500000100,true,52));
    assert(!r.ready(2,1750000100,true,150));
    assert(!r.ready(2,1900000100,true,151));
    assert(r.ready(2,2000000100,true,151));
    nxrec::Recorder::Metrics m{};
    m.frame(10000);m.frame(259999);m.frame(509999);m.frame(6800000);
    assert(m.frames==4 && m.gapCount==2 && m.maxGapUs==6290001);
    puts("Album recovery, 720p and 1080p budgets, idle release and gap statistics OK");
}
#include "capture_debug.hpp"
static void debugBudget() {
    using omnirec::needsTeslaRead;
    assert(!needsTeslaRead(5,5,true,false,false));
    assert(needsTeslaRead(6,5,true,false,false));
    assert(needsTeslaRead(5,5,false,false,false));
    assert(needsTeslaRead(5,5,true,true,false));
    assert(needsTeslaRead(5,5,true,false,true));
    omnirec::CaptureDebug d;
    d.acquired();
    d.begin();
    assert(d.live==1 && d.peak==1);
    for(unsigned mask=0;mask<8;mask++) {
        unsigned samples=0, panels=0, bars=0;
        for(unsigned t=0;t<100;t++) {
            omnirec::LayerPoll idle(t,mask&1,mask&2,mask&4,false);
            omnirec::LayerPoll open(t,mask&1,mask&2,mask&4,true);
            if(idle.needed()) {
                d.acquired(true);
                ++samples;
                d.released();
            }
            panels+=open.panels;
            bars+=open.bar;
        }
        assert(samples==(mask?10:0));
        assert(panels==((mask&6)?20:0));
        assert(bars==((mask&1)?10:0));
    }
    d.failed(12,true);
    d.failed(15);
    assert(d.peak==2 && d.live==1 && d.samples==70);
    assert(d.mainFailures==1 && d.auxFailures==1 && d.lastError==15);
    d.released();
    d.begin();
    assert(!d.live && !d.peak && !d.samples && !d.mainFailures && !d.auxFailures && !d.lastError);
}
int main(){ debugBudget(); capturePolicy(); controls(); simulate(30); simulate(60); }
