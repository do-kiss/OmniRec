"""Check production ReadSlot ranges, cache maintenance and early retry."""
from pathlib import Path
import tempfile,subprocess
nv=(Path(__file__).resolve().parents[1]/'stratosphere/sys-omnirec/source/applet_mitm_nv.cpp').read_text()
code=nv[nv.index('            bool copyLoan='):nv.index('            /* after the first full capture: handheld')]
test=r'''
#include <cassert>
#include <algorithm>
#include <cstring>
#include <cstdint>
using u8=uint8_t;using u32=uint32_t;using u64=uint64_t;
namespace ams::svc {using Handle=u32;}
#define LogLine(...) ((void)0)
constexpr u32 CornerBlockRows=6,FbBlockRow=983040,CornerBlockRowBytes=655360,ReadPiece=2097152;
constexpr u32 capacity=FbBlockRow*9;
u8 buf[capacity], *g_ind_buf=buf;
size_t g_ind_size=capacity;
bool g_release_mode=true, reuse=false;
constexpr size_t StreamStageSize=0x220000;
u8 *g_stage_buf=buf+capacity;
bool borrowed=true;
void RecordingStage(u8* p,size_t n){
    assert(p==g_stage_buf && n==2*StreamStageSize && borrowed);
    borrowed=false;
}
u32 cleans=0, total=0;
u64 armGetSystemTick(){static u64 tick; return ++tick;}
u64 armTicksToNs(u64 t){return t;}
bool DbgRead(u32,u8* target,u64 offset,size_t n) {
    assert(!borrowed && offset+n<=capacity);
    std::memset(target,n==64 && reuse?2:1,n);
    return true;
}
void armDCacheClean(u8* p,size_t n) {
    assert(p>=buf && p+n<=buf+g_ind_size);
    assert(p[0]==1 && p[n-1]==1);
    if(n!=capacity) assert(n==CornerBlockRowBytes && p==buf+cleans*FbBlockRow);
    ++cleans; total+=n;
}
struct Session {
    bool corner=true,mid_poll=false;
    u64 last_read=0,mid_poll_ns=0,prev_read_ns=0,MidReadMinNs=0,last_read_bytes=0,
        last_flush_ns=0,mid_collects=0,mid_poll_sum=0;
    struct {bool fn=false; bool Poll(){return false;}} idle_work;
    bool CornerFast(){return corner;}
    u32 ReadBytes(){return capacity;}
    bool SlotMayBeReused(u32){return reuse;}
''' +code+r'''
};
int main(){
    Session s; s.copyLoan=true;
    u64 ns=0;u32 sig=1;bool stale=false;
    assert(s.ReadSlot(0,0,&ns,&sig,&stale) && !stale && !sig);
    assert(s.loanReturns==1 && !s.copyLoan);
    assert(cleans==6 && total==6*CornerBlockRowBytes);
    for(u32 i=0;i<capacity;++i)
        assert(buf[i]==(i/FbBlockRow<6 && i%FbBlockRow<CornerBlockRowBytes));
    cleans=total=0; reuse=true;
    assert(s.ReadSlot(0,0,&ns,&sig,&stale) && stale && cleans==2);
    cleans=total=0; reuse=stale=false; s.corner=false;
    --g_ind_size;
    assert(!s.ReadSlot(0,0,&ns,&sig,&stale) && !cleans);
    ++g_ind_size;
    assert(s.ReadSlot(0,0,&ns,&sig,&stale) && !stale && cleans==1 && total==capacity);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    f=Path(tmp)/'copy.cpp'
    f.write_text(test)
    subprocess.run(['c++','-std=c++20',f,'-o',tmp+'/copy'],check=True)
    subprocess.run([tmp+'/copy'],check=True)
print('Copy: six corner rows, clean bounds, stale retry, undersized loan, full surface OK')
