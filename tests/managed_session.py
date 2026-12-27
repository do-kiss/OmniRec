"""Simulate B's lifetime under the stock sysmodule manager and A's loan handshake."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'sysmodules/sys-omnirec/source'
b=(root/'sysmodules/omnirec-donor/source/main.c').read_text()
a=(src/'memory_donor.cpp').read_text()
session=b[b.index('static int session('):b.index('int main(void)')]
accept=a[a.index('    u32 DonorRequest()'):a.index('    void DonorAcceptNv(')]
failed=a[a.index('    void DonorFailed('):a.index('    bool DonorIdle()')]
ctrl=(src/'control.cpp').read_text()
receiver=ctrl[ctrl.index('                Result Donate2('):ctrl.index('                Result DonateFailed(')]
assert 'Donate2, (OmniLoan loan,' in (src/'control.hpp').read_text()
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)
    client=path/'client.c'
    client.write_text(r'''
#include "loan_protocol.h"
#include <string.h>
#include <assert.h>
typedef uint64_t u64;
typedef uint32_t u32;
void buildLoan(void *dst,u32 request,u64 size) {
    const u64 nv_size=0x40000;
    '''+b[b.index('const OmniLoan in'):b.index('rc=serviceDispatchIn(&ctl, 12')]+r'''
    assert(sizeof in==24);
    memcpy(dst,&in,sizeof in);
}
''')
    subprocess.run(['cc','-std=c11','-I',root/'common','-I',src,'-c',client,'-o',path/'client.o'],check=True)
    f=path/'session.cpp'
    f.write_text(r'''
#include <cassert>
#include <atomic>
#include <mutex>
#include <cstring>
#include <cstdint>
#include "omni_version.h"
using u64=uint64_t; using u32=uint32_t;
#define _Static_assert static_assert
#define R_FAILED(x) ((x)!=0)
namespace os {using NativeHandle=int; constexpr int InvalidNativeHandle=-1;}
std::mutex loanLock;
std::atomic<u32> loanRequest{1};
std::atomic<int> g_state{0};u32 g_fail_rc=0;
int g_handle=-1,g_nv_handle=-1;
u64 g_size=0,g_nv_size=0;
'''+accept+failed+r'''
#include "loan_protocol.h"
extern "C" void buildLoan(void*,u32,u64);
using Result=int;
#define R_SUCCEED() return 0
#define MAKERESULT(...) 22
namespace sf {
struct CopyHandle {
    int value;
    int GetOsHandle(){return value;}
    void Detach(){value=-1;}
};
}
'''+receiver+r'''
void checkWire(u32 req,u32 mb){
    unsigned char data[24];
    buildLoan(data,req,u64(mb)<<20);
    OmniLoan packet;
    memcpy(&packet,data,sizeof packet);
    assert(packet.request==req && !packet.reserved);
    assert(packet.nv_size==0x40000 && packet.size+packet.nv_size==(u64(mb)<<20));
    sf::CopyHandle x{20},y{21};
    assert(!Donate2(packet,std::move(x),std::move(y)));
    assert(x.value==-1 && y.value==-1 && g_handle==20 && g_nv_handle==21);
    assert(g_size==packet.size && g_nv_size==packet.nv_size);
}
int smRefs=0;
int smInitialize(){assert(!smRefs);++smRefs;return 0;}
void smExit(){assert(smRefs==1);--smRefs;}
#define diagAbortWithResult(...) assert(false)
'''+b[b.index('static bool smOpen;'):b.index('static void lend(')]+r'''
struct Service { bool active; };
bool serviceIsActive(Service* s){return s->active;}
bool connectReady(Service* s,const char*){assert(smRefs==1);return s->active=true;}
void serviceClose(Service* s){s->active=false;}
int ticks=0,loans=0,mode=0,attempts=0,guards=0;
void earlyGuard(Service*){assert(smRefs==1);++guards;}
bool wake(Service*,u64 v) {
    if(!v)return mode==1;
    return ++attempts>2;
}
void svcSleepThread(u64){assert(++ticks<100);}
void lend(Service, u32 req){
    assert(!smRefs);
    ++loans;
    assert(!DonorAccept(req+256,0x29c0000,20,0x40000,21));
    assert(!DonorAccept(req,0x29c0000,20,123,21));
    DonorFailed(req+256,1);
    assert(DonorRequest()==req);
    checkWire(req,42);
    assert(DonorRequest()==1 && g_state==1);
    assert(!DonorAccept(req,0x29c0000,20,0x40000,21));
    g_handle=g_nv_handle=-1;
}
int serviceDispatchOut(Service*,int cmd,u32& r){
    assert(cmd==37);
    if(ticks<=3){assert(smRefs==1);r=0;return mode==4 && ticks==2;} // C is still starting A
    if(mode==3 && ticks==4) loanRequest=(ticks<<8)|42;
    if(ticks==5 || ticks==9) loanRequest=(ticks<<8)|42;
    r=ticks<12?DonorRequest():0;
    return mode==2 && ticks==6;
}
'''+session+r'''
int run(Service* c) {
    __appInit();
    int rc=session(c);
    assert(smRefs==(rc?1:0));
    __appExit();
    assert(!smRefs);
    return rc;
}
int main(){
    for(u32 mb:{22,26,30,34,38,42}){
        loanRequest=0xa1b200|mb;
        checkWire(loanRequest,mb);
        g_handle=g_nv_handle=-1;
    }
    Service c{true};
    for(int n=0;n<100;n++){
        ticks=attempts=loans=0;
        assert(!run(&c) && ticks==12 && loans==2 && c.active && guards==n+1);
    }
    ticks=attempts=loans=0; mode=1;
    assert(run(&c)==1 && !loans && c.active);
    ticks=attempts=loans=0; mode=2;
    assert(!run(&c) && ticks==6 && c.active);
    ticks=attempts=loans=0; mode=3;
    assert(!run(&c) && loans==3 && c.active);
    ticks=attempts=loans=0; mode=4;
    assert(!run(&c) && loans==2 && c.active);
    loanRequest=0x12a; DonorFailed(0x12a,42);
    assert(g_state==2 && g_fail_rc==42 && loanRequest==1);
}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',src,f,path/'client.o','-o',path/'test'],check=True)
    subprocess.run([path/'test'],timeout=4,check=True)
print('Managed session: C to C++ wire format, six loan sizes, 100 toggles, SM release before lending, reconnect before activation, two loans per session, late replies, failure, conflict and core exit OK')
