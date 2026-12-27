"""Run B's early VIC reservation against scripted service replies."""
from pathlib import Path
import subprocess,tempfile
source=(Path(__file__).resolve().parents[1]/'sysmodules/omnirec-donor/source/main.c').read_text()
code=source[source.index('static Result reserveZero('):source.index('static bool wake(')]
stub=r'''
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <stddef.h>
typedef uint32_t Result,u32,Handle;
typedef uint64_t u64;
typedef uint8_t u8;
typedef struct {bool active;} Service;
static Service earlyNv;
static unsigned char earlyTransfer[0x40000],earlyPage[4096];
static int step,failAt,handles,reports;
static u32 target;
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
#define MAKERESULT(a,b) 5
#define INVALID_HANDLE 0
#define Perm_None 0
static Result next(void) {return ++step==failAt?5:0;}
static bool connectReady(Service*s,const char*name){return s->active=!next();}
static bool serviceIsActive(Service*s){return s->active;}
static void serviceClose(Service*s){assert(s->active);s->active=false;}
static Result svcCreateTransferMemory(Handle*h,void*p,u32 bytes,int perm){
    assert(p==earlyTransfer && bytes==0x40000);
    if(next())return 5;
    *h=1; ++handles; return 0;
}
static void svcCloseHandle(Handle h){assert(h==1);--handles;}
static Result dispatch(u32 cmd){
    if(cmd==38){++reports;return 0;}
    assert(cmd==3);return next();
}
#define serviceDispatchIn(s,cmd,...) dispatch(cmd)
static void armDCacheFlush(void*p,size_t n){assert(p==earlyPage && n==4096);}
static Result svcSetMemoryAttribute(void*p,size_t n,u32 mask,u32 val){
    assert(p==earlyPage && n==4096 && mask==8 && val==8); return next();
}
static Result earlyOpen(const char*name,u32*fd){*fd=step;return next();}
static Result earlyIoctl(u32 fd,u32 cmd,void*p,size_t n){
    u32 *w=p;
    if(next())return 5;
    switch(cmd){
        case 0xc008010e: assert(n==8 && fd==3 && w[1]==9);break;
        case 0xc0080002: assert(n==8 && fd==8);break;
        case 0x40040007: assert(n==4 && fd==8 && *w==1000);break;
        case 0x40044801: assert(n==4 && fd==8 && *w==3); break;
        case 0xc0080101: assert(n==8 && fd==3 && *w==4096);w[1]=9;break;
        case 0xc0200104: assert(n==32 && fd==3 && *w==9);break;
        case 0xc0140009: assert(n==20 && fd==8 && *w==1 && w[3]==9); w[4]=target;break;
        default: assert(0);
    }
    return 0;
}
'''
test=r'''
int main(void){
    Service ctl={true};
    for(failAt=1;failAt<=13;failAt++){
        step=reports=0;earlyGuard(&ctl);
        assert(!earlyNv.active && !handles && reports==1 && step==failAt);
    }
    failAt=step=reports=0;target=0x20000;earlyGuard(&ctl);
    assert(!earlyNv.active && !handles && reports==1);
    step=reports=target=0;earlyGuard(&ctl);
    assert(earlyNv.active && !handles && reports==1);
    serviceClose(&earlyNv);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)/'guard.c'
    p.write_text(stub+code+test)
    subprocess.run(['cc','-std=c11','-fno-strict-aliasing',p,'-o',tmp+'/guard'],check=True)
    subprocess.run([tmp+'/guard'],check=True)
print('VIC guard: 13 failure points, nonzero cleanup, zero reservation and shutdown OK')
