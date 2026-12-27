"""Run the HOME post-wait frame selection with scripted present/fence states."""
from pathlib import Path
import tempfile,subprocess
src=(Path(__file__).resolve().parents[1]/'stratosphere/sys-omnirec/source/applet_mitm_nv.cpp').read_text()
start=src.index('                        // The compositor may have advanced')
body=src[start:src.index('                        ++pick_waited;',start)]
test=r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
using u32=uint32_t;
struct PresentSnap{u32 count;int slot;u32 fence_n;int fence;};
std::atomic<bool> g_ui_session_active{true};
std::atomic<u32> g_queue_count{13};
constexpr u32 PresentRingSize=8,nslots=7;
int state[8]={};
int slot[8]={};
bool ReadPresent(u32 n, PresentSnap*p) {
    *p={n,slot[n%8],1,state[n%8]};
    return true;
}
int FenceState(u32,int f){return f;}
u32 now=0;
u32 armGetSystemTick(){return now;}
u32 armTicksToNs(u32 t){return t;}
u32 selectFrame(u32 count,bool homeExit){
    u32 waitStart=0,homeResyncs=0;
    PresentSnap oldest{count,1,1,1},pick=oldest;
''' +body+r'''
    assert(homeResyncs==unsigned(pick.count!=count));
    return pick.count;
}
int main(){
    state[13%8]=0;state[12%8]=1;state[11%8]=1;
    assert(selectFrame(10,false)==10 && selectFrame(10,true)==12);
    now=20000000; assert(selectFrame(10,false)==12);
    state[13%8]=-1;slot[12%8]=7;assert(selectFrame(10,true)==11);
    slot[11%8]=-1;assert(selectFrame(10,true)==10);
    state[13%8]=1;g_ui_session_active=false;assert(selectFrame(10,true)==10);
    g_ui_session_active=true;g_queue_count=1;state[1]=1;
    assert(selectFrame(0xffffffffu,true)==1);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source=Path(tmp)/'home.cpp'
    source.write_text(test)
    subprocess.run(['c++','-std=c++20',source,'-o',tmp+'/home'],check=True)
    subprocess.run([tmp+'/home'],check=True)
print("HOME resync: exit, delayed compositor, pending/unknown fences, invalid slots, game isolation and wrap OK")

wait=src[src.index('            bool WaitPresentFence('):src.index('            static int FenceState(')]
probe=r'''
#include <cstdint>
#include <cassert>
#include <memory>
using u32=uint32_t; using u64=uint64_t; using s32=int32_t;
u64 now;
u64 armGetSystemTick(){return now;}
u64 armTicksToNs(u64 t){return t;}
namespace os { void SleepThread(int us){ now+=us*1000; } }
struct TimeSpan {static int FromMicroSeconds(int v){return v;}};
#define R_FAILED(x) ((x)!=0)
int NvHostIocCtrlSyncptRead;
bool ready;
template<class T> int NvIoctl(u32,int,T*p,size_t,u32*){p->value=ready?1:0;return 0;}
struct Session {
    u32 CtrlFd(){return 1;}
    bool homeExit=true;
    struct {bool Poll(){return false;}} idle_work;
    u64 FenceTimeoutNs=250000000,fence_wait_sum=0,fence_wait_max=0;
    u32 fence_waits=0,fence_unknown=0,fence_timeouts=0,homeSlices=0;
''' + wait + r'''
};
int main(){
    Session s;
    u64 f[4]={1,1,1,1};
    assert(!s.WaitPresentFence(4,f,true));
    assert(now>=8000000 && now<=8250000 && s.homeSlices==1 && !s.fence_timeouts);
    ready=true;
    assert(s.WaitPresentFence(4,f,true) && s.homeSlices==1);
    ready=false;now=0;s.homeExit=false;
    assert(s.WaitPresentFence(1,f) && now>=250000000 && s.fence_timeouts==1);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source=Path(tmp)/'wait.cpp'
    source.write_text(probe)
    subprocess.run(['c++','-std=c++20',source,'-o',tmp+'/wait'],check=True)
    subprocess.run([tmp+'/wait'],check=True)
print('HOME fence: pending frame deferred at 8 ms, ready retry and ordinary game timeout OK')
