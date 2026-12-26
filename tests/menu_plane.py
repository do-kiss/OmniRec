"""Exercise the actual VIC menu conversion, lifetime and placement without a Switch."""
from pathlib import Path
import subprocess,tempfile
src=Path(__file__).resolve().parents[1]/'stratosphere/sys-omnirec/source'
t=(src/'applet_mitm_overlay.cpp').read_text()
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
#include "video_badge.hpp"
using u8=uint8_t; using u16=uint16_t; using u32=uint32_t; using u64=uint64_t;
namespace vic {constexpr u32 PIXFMT_A8R8G8B8=1;}
namespace omnirec {
bool enabled=true; u8 layers=DefaultLayers; u32 key=0;
bool recordsLayer(VideoLayer k){return layers&layerBit(k);}
bool wantsMenuFrame(){return enabled && recordsLayer(VideoLayer::Menu);}
u32 videoBadge(){return recordsLayer(VideoLayer::Badge)?key:0;}
}
namespace os {using SdkMutex=std::mutex;}
u64 now=1000000000;
u64 armGetSystemTick(){return now;}
u64 armTicksToNs(u64 t){return t;}
void armDCacheFlush(void*,size_t){}
void LogLine(const char*,...){}
''' + section('    struct OverlayPlane','    /* the overlays showing',(src/'applet_mitm_overlay.hpp').read_text()) + section('constinit std::atomic<bool> g_calibrated','alignas(os::ThreadStackAlignment)') + section('constinit u16 g_src_off','        bool FileThere') + section('u32 Fnv(', '        bool IsAllZero') + section('void ConvertTeslaCols','        /* counters for') + section('constinit u32 g_bar_copies','constinit u64 g_work_ns') + section('constinit u32 g_tesla_gen_seen','        void StepTesla') + section('void StepBadge()', '        void OverlayThread') + section('void CloseMenuPlane','    void OverlaySetCalibrated') + section('u32 OverlayPlanes','    void OvlNoteTeslaTransaction') + '''
alignas(4096) u8 area[AreaNeeded],cache[CachedNeeded],input[TeslaSrcBuf];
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
        g_tesla_present_tick=now;g_tesla_pub=2;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Overlays));
        g_menu_tick=now;g_tesla_pub=2|MenuPlane;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Menu));
        g_tesla_pub=0;g_qs_pub=2;g_qs_active=true;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Quick));
        g_qs_active=false;g_fs_active=true;g_fs_pub=2;
        assert(OverlayPlanes(p,3)==other+recordsLayer(VideoLayer::Power));
        g_fs_active=false;
    }
    puts("64 visibility combinations, three simultaneous layers and six timer positions OK");
    puts("Menu capture: six bands, RGBA conversion, dirty strips, alignment, disable, timeout and close OK");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/'plane.cpp'
    path.write_text(code)
    subprocess.run(['c++','-O2','-std=c++20','-I',src,path,'-o',path.with_suffix('')],check=True)
    subprocess.run([path.with_suffix('')],check=True)
