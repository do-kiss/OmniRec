"""Exercise the actual VIC menu conversion, lifetime and placement without a Switch."""
from pathlib import Path
import subprocess,tempfile
src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
t=(src/'overlay_capture.cpp').read_text()
net=(src/'recording_output.cpp').read_text()
def section(a,b,text=t):
    start=text.index(a)
    return text[start:text.index(b,start)]
code=r'''
#include <atomic>
#include <mutex>
#include <cstdint>
#include <cstring>
#include <cassert>
#include <cstdio>
#include "features.hpp"
#include "capture_debug.hpp"
#include "tesla_geometry.hpp"
namespace teslageo=ams::mitm::applet::teslageo;
using s32=int32_t;
template<class F> struct Exit { F f; ~Exit(){ f(); } };
struct Guard { template<class F> auto operator+(F f) { return Exit<F>{f}; } };
#define GUARD_NAME1(x) end_##x
#define GUARD_NAME(x) GUARD_NAME1(x)
#define ON_SCOPE_EXIT auto GUARD_NAME(__LINE__)=Guard{}+[&]()
#include "video_badge.hpp"
using u8=uint8_t; using u16=uint16_t; using u32=uint32_t; using u64=uint64_t;
namespace vic {constexpr u32 PIXFMT_A8R8G8B8=1;}
namespace omnirec {
bool ownMenuVisible(){return false;}
bool enabled=true; u8 layers=DefaultLayers; u32 key=0;
bool recordsLayer(VideoLayer k){return layers&layerBit(k);}
bool wantsMenuFrame(){return enabled && recordsLayer(VideoLayer::Menu);}
u32 videoBadge(){return recordsLayer(VideoLayer::Badge)?key:0;}
}
namespace os {using SdkMutex=std::mutex;}
std::atomic<u32> g_tesla_txns{}, g_tesla_presents{};
u64 now=1000000000;
u64 armGetSystemTick(){return now;}
u64 armTicksToNs(u64 t){return t;}
void armDCacheFlush(void*,size_t){}
void LogLine(const char*,...){}
''' + section('    struct OverlayPlane','    /* the overlays showing',(src/'overlay_capture.hpp').read_text()) + section('constinit std::atomic<bool> g_calibrated','alignas(os::ThreadStackAlignment)') + section('constinit u16 g_src_off','        bool FileThere') + section('u32 Fnv(', '        /* an attached overlay process') + section('void ConvertTeslaCols','        /* counters for') + section('constinit u32 g_bar_copies','constinit u64 g_work_ns') + section('constinit u32 g_tesla_gen_seen','        void StepTesla') + section('void StepBadge()', '        void OverlayThread') + section('void CloseMenuPlane','    void OverlaySetCalibrated') + section('u32 OverlayPlanes','    void OvlNoteTeslaTransaction') + '''
alignas(4096) u8 area[AreaNeeded],cache[CachedNeeded],input[TeslaSrcBuf];
namespace svc {constexpr int InvalidHandle=0;}
struct Proc {int h; u64 pid,base;} g_od{},g_tesla{};
constexpr u64 TeslaProgramId=1;
u64 process=3;
alignas(4096) u8 slots[TeslaRegion];
bool torn=false,fail=false;
bool Acquire(Proc &p,u64){
    assert(!g_od.h); if(p.h)return true;
    p.h=1;p.pid=process;omnirec::captureDebug.acquired(true);return true;
}
void ReleaseSample(Proc &p){if(p.h){p.h=0;omnirec::captureDebug.released();}}
u64 FindRegion(int,u64,const char* = nullptr){return 1;}
void Pump(Proc&){}
int FindTeslaEntry(int,u64 *out){*out=1;return 0;}
s32 ParseParcelSlot(const u8 *in,size_t n){return n ? *in : -1;}
bool DbgRead(int h,u8 *dst,u64 src,size_t n){
    assert(h && src && src-1+n<=sizeof slots);
    if(fail)return false;
    std::memcpy(dst,slots+src-1,n);
    if(torn && n==TeslaSrcBuf)dst[1]^=0xf0;
    return true;
}
''' + section('void StepTeslaStartup(','        void StepTesla(bool enabled)') + '''
''' + section('void StepTesla(bool enabled)', '        // Only update the timer') + section('void OvlNoteTeslaTransaction(', '\n\n}') + '''
namespace omnirec {
    enum class Session { Cold, Suppressed, Tracked };
    std::atomic<Session> session{Session::Tracked};
    std::atomic<u32> launchMask{5};
    bool active=true,pending=false;
    u64 nowMs(){return now/1000000;}
    void reserveMenu(u64){}
''' + section('static constinit std::atomic<uint32_t> menuWakeCount', 'uint32_t captureMapping(',net) + '''
}
bool wasRecording=false;
u32 wakeSeen=0;
void pollWake(bool recording){
''' + section('                    const u32 wake = ::omnirec::menuWakeSequence();','                    if (!g_area_up.load') + '''
}
int main(){
    g_area=area;g_cached=cache;g_area_dev=1;g_area_up=true;g_calibrated=true;
''' +section('            for (u32 y = 0; y < 8; ++y) {','            g_od.name',t[t.index('void OverlayThread'):])+section('                        u16 *rg =','                    }\n                    const u64 t0 = NowNs();')+'''
    OverlayPlane p[3]{};
    assert(!OverlayPlanes(p,2));
    SubmitMenuPlane(input,sizeof input-1,false);
    assert(!OverlayPlanes(p,2));
    for(unsigned c=0;c<6;c++) {
        input[c*TeslaSrcRow]=0x0f;
        input[c*TeslaSrcRow+1]=0xf0;
    }
    SubmitMenuPlane(input,sizeof input,false);
    assert(OverlayPlanes(p,2)==1 && p->x==0 && p->w==448 && p->h==720);
    for(unsigned c=0;c<6;c++) {
        const u8* pixel=area+p->dev-1+c*TeslaDstRow;
        assert(pixel[0]==255 && !pixel[1] && !pixel[2] && pixel[3]==255);
        assert(!pixel[7]);
    }
    SubmitMenuPlane(input,sizeof input,false);
    assert(g_tesla_frames==1 && g_tesla_rows==6);
    SubmitMenuPlane(input,sizeof input,true);
    assert(OverlayPlanes(p,2)==1 && p->x==832);
    input[0]=0xf0;
    SubmitMenuPlane(input,sizeof input,true);
    assert(g_tesla_rows==13 && OverlayPlanes(p,2)==1 && area[p->dev]==255);
    omnirec::enabled=false;
    assert(!OverlayPlanes(p,2));
    omnirec::enabled=true;
    now+=TeslaHoldNs;
    assert(!OverlayPlanes(p,2));
    SubmitMenuPlane(input,sizeof input,false);
    assert(OverlayPlanes(p,2)==1);
    CloseMenuPlane();
    assert(!OverlayPlanes(p,2));
    using namespace omnirec;
    for(unsigned slot=0;slot<6;slot++) {
        layers=AllLayers;
        key=0x80000000u|(slot<<26)|(35u<<19)|3601;
        StepBadge();
        assert(OverlayPlanes(p,3)==1 && p->dw==203 && p->dh==50);
        assert(p->x==(slot%3==0?11:slot%3==1?535:1057) && p->y==(slot<3?20:650));
        const auto *image=reinterpret_cast<const u32*>(area+p->dev-1);
        assert((image[video_badge::pixelIndex(50,37)]>>24)==166);
        assert(image[video_badge::pixelIndex(0,0)]==0);
        auto page=g_badge_pub.load(); StepBadge(); assert(page==g_badge_pub);
    }
    g_bar_change_tick=now;g_bar_pub=2;
    for(unsigned bits=0;bits<64;bits++){
        layers=bits;
        StepBadge();
        const auto other=unsigned(recordsLayer(VideoLayer::Volume))+recordsLayer(VideoLayer::Badge);
        g_tesla_present_tick=now;g_tesla_until_ns=now+TeslaBridgeNs;g_tesla_pub=2;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Overlays));
        g_menu_tick=now;g_tesla_pub=2|MenuPlane;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Menu));
        g_tesla_pub=0;g_qs_pub=2;g_qs_active=true;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Quick));
        g_qs_active=false;g_fs_active=true;g_fs_pub=2;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Power));
        g_fs_active=false;
    }
    layers=DefaultLayers;
    g_badge_pub=g_bar_pub=g_tesla_pub=0;
    omnirec::captureDebug.acquired();
    g_tesla_present_tick=0;g_tesla_until_ns=0;
    g_tesla_txns=812;
    pollWake(true);
    assert(g_startup.until>now);
    auto sample=[&](u8 first,u8 second,bool expected){
        now+=80000000;
        slots[1]=first; slots[TeslaSrcBuf+1]=second;
        StepTesla(true);
        assert(!g_tesla.h && omnirec::captureDebug.live==1);
        assert(OverlayPlanes(p,3)==unsigned(expected));
    };
    sample(0xf0,0xf0,false); // static content at launch
    sample(0xf0,0xf0,false);
    sample(0xf1,0xf0,false); // only one slot changed
    sample(0xf2,0xf1,true);
    ++g_tesla_txns; assert(OverlayPlanes(p,3)==1); // no queueBuffer yet
    now+=120000000; assert(!OverlayPlanes(p,3));
    sample(0xf3,0xf2,true);
    sample(0,0xf3,false); // one slot cleared
    sample(1,2,false); // RGB with no alpha
    torn=true; sample(0xf4,0xf4,false); torn=false;
    fail=true; sample(0xf5,0xf5,false); fail=false;
    sample(0xf6,0xf6,false); // reacquire baseline
    sample(0xf7,0xf7,true);
    sample(0xf7,0xf7,false);
    g_tesla_present_tick=now;
    slots[1]=0;
    StepTesla(true);
    assert(!g_startup.until && !OverlayPlanes(p,3));
    pollWake(false);
    now+=1000000000;
    pollWake(true); // next recording, same sysmodule and old transactions
    sample(0xf8,0xf8,false);
    sample(0xf9,0xf9,true);
    ++g_tesla_buffers_gen;
    assert(!OverlayPlanes(p,3));
    sample(0xfa,0xfa,false);
    sample(0xfb,0xfb,true);
    ++process;
    sample(0xfc,0xfc,false);
    sample(0xfd,0xfd,true);
    now+=7000000000ull;
    const auto count=omnirec::captureDebug.samples.load();
    sample(0xff,0xff,false);
    assert(!g_startup.until && omnirec::captureDebug.samples==count);
    assert(!omnirec::menuKeys(1));
    pollWake(true); assert(!g_startup.until);
    assert(omnirec::menuKeys(5));
    pollWake(true);
    sample(0xfa,0xfa,false);
    assert(omnirec::menuKeys(5)); // holding must not restart the window
    pollWake(true);
    sample(0xfb,0xfb,true);
    for(unsigned i=0;i<140;i++) sample(0xf0+(i&1),0xf0+(i&1),true);
    sample(0,0,false);
    pollWake(false);
    layers=0;
    pollWake(true);
    assert(!g_startup.until);
    layers=DefaultLayers;
    const u8 slot=0;
    auto submit=[&](u32 code){OvlNoteTeslaTransaction(code,&slot,1);};
    auto waitMs=[&](unsigned ms){
        const auto count=captureDebug.samples.load();
        for (unsigned i=0;i<ms;i++) {
            now+=1000000;
            if (!(i%10)) StepTesla(true);
            assert(OverlayPlanes(p,3)==1);
            if(i>=300) assert(!g_tesla.h && captureDebug.live==1);
        }
        assert(captureDebug.samples==count);
    };
    submit(10); submit(14); slots[1]=0xf0;
    submit(7); StepTesla(true);
    // Same VI session transitions from fast menu to Full at ~2 Hz.
    for(unsigned i=0;i<10;++i){now+=16666667; submit(7); StepTesla(true);}
    for(unsigned ms:{529,527,519,515,517,523,538,532,537,535,531,610}) {
        waitMs(ms);
        submit(7); StepTesla(true);
        assert(g_tesla_display_ns>TeslaBridgeNs);
        assert(!g_tesla.h && captureDebug.live==1);
    }
    waitMs(500);
    // Transparent RGB and padding outside the 720 visible rows must not linger.
    slots[1]=0x0f;slots[TeslaSrcBuf-1]=0xff;
    submit(7);StepTesla(true);
    assert(!OverlayPlanes(p,3) && !g_tesla.h);
    for(unsigned code:{11,10,14}){
        now+=500000000; slots[1]=0xe0; submit(7); StepTesla(true);
        assert(OverlayPlanes(p,3)==1);
        submit(code); assert(!OverlayPlanes(p,3));
        submit(7); assert(!OverlayPlanes(p,3)); // no revival on slot reuse
        StepTesla(true); assert(OverlayPlanes(p,3)==1);
    }
    waitMs(540);submit(7);StepTesla(true);
    waitMs(700);submit(7);StepTesla(true);
    assert(g_tesla_display_ns==925000000);
    waitMs(924);
    now+=1000000; assert(!OverlayPlanes(p,3));
    submit(11);StepTesla(true);
    assert(!g_tesla.h && captureDebug.live==1);
    assert(TeslaDisplayNs(1050000000)==TeslaLimitNs);
    puts("Full mode: 2 Hz replay, unchanged frames, clear, disconnect, reconnect, new buffers and expiry OK");
    assert(omnirec::captureDebug.peak==2);
    puts("Tesla: repeat recording, old transactions, PID and buffers, late key, 11s activity, close and disabled OK");
    omnirec::captureDebug.released();
    puts("Tesla startup: stale, single slot, alpha, timeout, handoff, torn, retry and KDebug budget OK");
    puts("64 visibility combinations, three simultaneous layers and six timer positions OK");
    puts("Menu capture: six bands, RGBA conversion, dirty strips, alignment, disable, timeout and close OK");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/'plane.cpp'
    path.write_text(code)
    subprocess.run(['c++','-O2','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',src,path,'-o',path.with_suffix('')],check=True)
    subprocess.run([path.with_suffix('')],check=True)
