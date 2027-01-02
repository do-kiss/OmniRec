"""Exercise the production frame acquisition path against scripted driver replies."""
from pathlib import Path
import tempfile,subprocess
src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
nv=(src/'video_capture.cpp').read_text()
members=nv[nv.index('            bool ip_ready'):nv.index('            NvfCtx x =',nv.index('            bool ip_ready'))]
pin=nv[nv.index('            u32 InPlaceId('):nv.index('            bool copyLoan=')]
test=r'''
#include "capture_policy.hpp"
#include <atomic>
#include <cassert>
using u8=uint8_t;using u32=uint32_t;using s32=int32_t;using u64=uint64_t;using Result=int;
namespace ams::svc {using Handle=u32;}
#define R_SUCCEEDED(x) ((x)==0)
#define LogLine(...) ((void)0)
u64 tick=10, last_flush_ns=0;
u64 armGetSystemTick(){return tick;}
u64 armTicksToNs(u64 value){return value;}
bool g_ui_session_active=false;
std::atomic<u64> g_live_pid{160},g_applet_target_pid{};
bool DbgRead(u32,u8*,u64,size_t){return true;}
unsigned imports=0,drops=0,maps=0,unmaps=0,guards=0;
constexpr u32 NvmapIocParam=3,NvmapIocFromId=1,NvHostIocChannelMapCmdBuf=2;
struct MapCmdBufArgs {u32 num_handles,handle_id_in,phys_addr_out;};
u32 address=0;
bool reject=false;
int NvIoctl(u32,u32 cmd,void *p,size_t,u32*err) {
    if(cmd==3) {
        auto q=static_cast<u32*>(p);
        q[2]=q[1]*4096;
        return 0;
    }
    if(cmd==1) {
        ++imports;static_cast<u32*>(p)[1]=5;
    } else {
        auto &m=*static_cast<MapCmdBufArgs*>(p);
        assert(cmd==2 && m.num_handles==1 && m.handle_id_in==5);
        if(reject){*err=11;return 0;}
        ++maps;m.phys_addr_out=address;
    }
    return 0;
}
void UnmapCmdBuffer(u32,u32){++unmaps;}
void NvmapDropRef(u32,u32){++drops;}
void AbsorbDeviceZero(u32,u32){assert(unmaps==maps);++guards;}
struct Capture {
    u32 vfd=1,nvfd=2,nslots=2,slot_nv[8]={},nv_obj=3,slot_off[8]={0,0x870000},buf_bytes=0x870000;
''' +members+pin+r'''
};
int main(){
    Capture c; c.ip_ready=true;
    u64 ns=0;u32 sig=0;
    auto frame=[&](int slot=1){return c.InPlace(1,1,slot,22,&ns,&sig);};
    assert(!frame(-1) && !frame(2) && !imports);
    assert(!frame() && c.ip_ready && guards==1 && drops==1 && unmaps==1);
    address=0x400000;
    tick+=49999999;assert(!frame() && imports==1);
    assert(frame(0) && c.input_addr==address);
    c.ReleaseInput();
    assert(!frame() && imports==2);
    ++tick;assert(frame() && c.input_addr==0xc70000 && sig==22 && c.ip_recovered==1);
    c.ReleaseInput();c.ReleaseInput();
    assert(unmaps==maps && drops==imports);
    address=0xfffff000;assert(!frame() && !c.input_addr);
    tick+=50000000; reject=true;assert(!frame());
    tick+=250000000;reject=false;address=0;assert(!frame() && guards==1);
    tick+=1000000000;address=0x500000;
    assert(frame(0) && c.ip_recovered==1);
    c.ReleaseInput();
    assert(frame(1) && c.ip_recovered==2);
    assert(c.pins[1].zero==2 && c.pins[1].overflow==1 && c.pins[1].ok==2);
    assert(c.pins[1].attempts==6 && c.pins[1].mapped==5 && c.pins[0].ok==2);
    c.ReleaseInput();
    assert(c.pins[1].paramMask==0x36 && c.pins[1].kind==20480);
    address=0;
    for(int i=0;i<3;++i){tick+=4000000000ull;assert(!frame(0));}
    unsigned prior=imports;
    tick+=5000000000ull;assert(!frame(0) && imports==prior);
    g_ui_session_active=true;reject=true;assert(!frame() && !c.ip_ready);
    assert(unmaps==maps && drops==imports);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    f=Path(tmp)/'test.cpp'
    f.write_text(test)
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',src,f,'-o',tmp+'/test'],check=True)
    subprocess.run([tmp+'/test'],check=True)
print('VIC pin: zero, overflow, rejected handle, backoff, recovery, cleanup and HOME fallback OK')
