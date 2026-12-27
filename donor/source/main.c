// B is the switchable session PID. Its heap is lent to A only on demand.
#include "../../stratosphere/sys-omnirec/source/launcher_protocol.h"
#include "../../stratosphere/sys-omnirec/source/omni_version.h"
#include <string.h>
#include "../../stratosphere/sys-omnirec/source/loan_protocol.h"
#include <switch.h>

u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;   /* the launcher's SD card */

/* libnx's own heap stays tiny and static, so svcSetHeapSize is ours alone */
#define INNER_HEAP_SIZE 0x4000
static char g_inner_heap[INNER_HEAP_SIZE];

void __libnx_initheap(void) {
    extern char *fake_heap_start;
    extern char *fake_heap_end;
    fake_heap_start = g_inner_heap;
    fake_heap_end   = g_inner_heap + sizeof(g_inner_heap);
}

static bool smOpen;

void __appInit(void) {
    if (R_FAILED(smInitialize())) { diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM)); }
    smOpen=true;
}

static void releaseSm(void) {
    if (!smOpen) return;
    smExit();
    smOpen=false;
}

void __appExit(void) { releaseSm(); }

static void lend(Service ctl, u32 request) {
    const u32 cap_mb=request & 255;
    /* the largest the Applet pool grants (2 MB steps, the heap unit). Not
     * below 22: the module streams from no less (MinCaptureBytes in
     * applet_mitm_nv.cpp), and a smaller loan only held memory the applets
     * could have had. */
    static const u32 sizes_mb[] = { 42, 38, 34, 30, 26, 22 };
    void *addr = NULL;
    u64 size = 0;
    for (u32 i = 0; i < sizeof(sizes_mb) / sizeof(sizes_mb[0]); ++i) {
        if (sizes_mb[i] > cap_mb) { continue; }
        if (R_SUCCEEDED(svcSetHeapSize(&addr, (u64)sizes_mb[i] << 20))) { size = (u64)sizes_mb[i] << 20; break; }
    }

    Handle tmem = INVALID_HANDLE, nv_tmem = INVALID_HANDLE;
    /* v0.7.13: the top 256 KB is nvdrv's transfer memory for the module's
     * engines (Donate2, cmd 12) - it was 256 KB of the module's own memory,
     * in the System group sysmodules share with am */
    const u64 nv_size = 0x40000;
    Result rc = size > nv_size ? svcCreateTransferMemory(&tmem, addr, size - nv_size, Perm_None) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    if (R_SUCCEEDED(rc)) { rc = svcCreateTransferMemory(&nv_tmem, (u8 *)addr + size - nv_size, nv_size, Perm_None); }
    if (R_SUCCEEDED(rc)) {
        const OmniLoan in = { .request=request, .reserved=0, .size=size-nv_size, .nv_size=nv_size };
        rc=serviceDispatchIn(&ctl, 12, in, .in_num_handles = 2, .in_handles = { tmem, nv_tmem });
    }
    if (tmem != INVALID_HANDLE) svcCloseHandle(tmem);
    if (nv_tmem != INVALID_HANDLE) svcCloseHandle(nv_tmem);
    if (R_FAILED(rc)) {
        const struct { u32 request, error; } in = {request,rc};
        serviceDispatchIn(&ctl,11,in);
    }
    // Do not terminate a donor while the video engines still own its pages.
    if (size != 0) {
        while (R_FAILED(svcSetHeapSize(&addr, 0))) { svcSleepThread(5000000ull); }
    }
}

// Check registration before connecting. A missing service can otherwise
// block GetService while the core is off or the package is incomplete.
static bool connectReady(Service *out, const char *name) {
    const SmServiceName key=smEncodeName(name);
    u8 present=0;
    return R_SUCCEEDED(tipcDispatchInOut(smGetServiceSessionTipc(),65100,key,present)) &&
           (present&1) && R_SUCCEEDED(smGetService(out,name));
}
// The recording heap must remain completely releasable. Use a separate
// nvdrv session in B, with one page of our own and no GPU jobs or game handles.
static Service earlyNv;
static u8 earlyTransfer[0x40000] __attribute__((aligned(4096)));
static u8 earlyPage[4096] __attribute__((aligned(4096)));

static Result earlyOpen(const char *name,u32 *fd) {
    struct {u32 fd,error;} out={0};
    Result rc=serviceDispatchOut(&earlyNv,0,out,
        .buffer_attrs={SfBufferAttr_HipcMapAlias|SfBufferAttr_In},
        .buffers={{name,strlen(name)}});
    *fd=out.fd;
    return R_FAILED(rc)?rc:out.error;
}
static Result earlyIoctl(u32 fd,u32 cmd,void *data,size_t size) {
    const struct {u32 fd,cmd;} in={fd,cmd};
    u32 error=0;
    Result rc=serviceDispatchInOut(&earlyNv,1,in,error,
        .buffer_attrs={SfBufferAttr_HipcAutoSelect|SfBufferAttr_In,SfBufferAttr_HipcAutoSelect|SfBufferAttr_Out},
        .buffers={{data,size},{data,size}});
    return R_FAILED(rc)?rc:error;
}
static Result reserveZero(u32 *address,u32 *stage) {
    *stage=1;
    if(!connectReady(&earlyNv,"nvdrv:t")) return MAKERESULT(Module_Libnx,LibnxError_NotInitialized);
    Handle transfer=INVALID_HANDLE;
    const u32 bytes=sizeof earlyTransfer;
    *stage=2;
    Result rc=svcCreateTransferMemory(&transfer,earlyTransfer,bytes,Perm_None);
    if(R_FAILED(rc)) return rc;
    *stage=3;
    rc=serviceDispatchIn(&earlyNv,3,bytes,.in_num_handles=2,
                         .in_handles={CUR_PROCESS_HANDLE,transfer});
    svcCloseHandle(transfer);
    if(R_FAILED(rc)) return rc;
    // Use the same order, memory attributes and channel initialization
    // as RunVicBlit. No submit or foreign handles on this channel.
    u32 map=0,vic=0;
    *stage=4;
    if(R_FAILED(rc=earlyOpen("/dev/nvmap",&map))) return rc;
    struct {u32 size,handle;} create={sizeof earlyPage,0};
    *stage=5;
    if(R_FAILED(rc=earlyIoctl(map,0xc0080101,&create,sizeof create))) return rc;
    struct {u32 handle,heap,flags,align; u8 kind,pad[7]; u64 addr;} alloc={
        .handle=create.handle,.align=4096,.addr=(u64)earlyPage};
    *stage=6;
    if(R_FAILED(rc=earlyIoctl(map,0xc0200104,&alloc,sizeof alloc))) return rc;
    armDCacheFlush(earlyPage,sizeof earlyPage);
    *stage=7;
    if(R_FAILED(rc=svcSetMemoryAttribute(earlyPage,sizeof earlyPage,8,8))) return rc;
    struct {u32 id,handle;} identity={0,create.handle};
    *stage=8;
    if(R_FAILED(rc=earlyIoctl(map,0xc008010e,&identity,sizeof identity))) return rc;
    *stage=9;
    if(R_FAILED(rc=earlyOpen("/dev/nvhost-vic",&vic))) return rc;
    u32 sync[2]={0,0};
    *stage=10;
    if(R_FAILED(rc=earlyIoctl(vic,0xc0080002,sync,sizeof sync))) return rc;
    *stage=11;
    if(R_FAILED(rc=earlyIoctl(vic,0x40044801,&map,sizeof map))) return rc;
    u32 timeout=1000;
    *stage=12;
    if(R_FAILED(rc=earlyIoctl(vic,0x40040007,&timeout,sizeof timeout))) return rc;
    *stage=13;
    struct {u32 count,reserved,compressed,handle,address;} pin={
        .count=1,.handle=create.handle,.address=~0u};
    rc=earlyIoctl(vic,0xc0140009,&pin,sizeof pin);
    if(R_SUCCEEDED(rc)) *address=pin.address;
    return rc;
}
static void earlyGuard(Service *ctl) {
    u32 address=~0u,stage=0;
    const Result rc=reserveZero(&address,&stage);
    // Closing the dedicated session drops all its device and memory handles.
    if((R_FAILED(rc) || address!=0) && serviceIsActive(&earlyNv)) serviceClose(&earlyNv);
    const struct {u32 result,address,stage;} report={rc,address,stage};
    serviceDispatchIn(ctl,38,report);
}
static bool wake(Service *guard, u64 version) {
    const struct {u64 version,abi;} req={version,OMNI_LAUNCH_ABI};
    u32 ack=0;
    return R_SUCCEEDED(serviceDispatchInOut(guard,0,req,ack)) && ack==OMNI_LAUNCH_ABI;
}
static int session(Service *guard) {
    u64 version=0;
    _Static_assert(sizeof(OMNI_VERSION)<=8,"version");
    memcpy(&version,OMNI_VERSION,sizeof(OMNI_VERSION));
    // A rapid off/on can overlap C dropping its old control connection.
    for(int n=0;!wake(guard,version);++n) {
        if(n>=100) return 1;
        svcSleepThread(20000000);
    }
    // C may wait up to two minutes for HOME before admitting the recorder.
    Service ctl={0};
    bool active=false;
    int result=1;
    for(unsigned n=0;active || n<7200;++n) {
        if(!active && wake(guard,0)) break; // rejected, e.g. capture conflict
        if(serviceIsActive(&ctl) || (!active && connectReady(&ctl,"omrec"))) {
            u32 request=0;
            if(R_FAILED(serviceDispatchOut(&ctl,37,request))) {
                serviceClose(&ctl);
                if(active) break;
            } else if(request) {
                if(!active) {
                    if(request==1) earlyGuard(&ctl);
                    // All lookups are complete. The control and NV handles
                    // remain valid after closing our Applet-group SM session.
                    releaseSm();
                    active=true;
                }
                result=0;
                if((request&255)>=22 && (request&255)<=42) lend(ctl,request);
            } else if(active) break;
        }
        svcSleepThread(20000000);
    }
    if(serviceIsActive(&ctl)) serviceClose(&ctl);
    return result;
}
int main(void) {
    Service guard={0};
    for(int n=0;n<500;++n) {
        if(connectReady(&guard,OMNI_LAUNCH_SERVICE)) {
            int result=session(&guard);
            if(serviceIsActive(&earlyNv)) serviceClose(&earlyNv);
            serviceClose(&guard);
            return result;
        }
        svcSleepThread(20000000);
    }
    return 1;
}
