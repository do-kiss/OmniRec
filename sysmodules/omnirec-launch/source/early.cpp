#include "mapping_probe.hpp"
#include <cstdlib>
#include "omni_ini.hpp"
#include "mapping_ownership.hpp"

#include "launcher_protocol.h"
#include "omni_version.h"
extern "C" int RunController(u64 expected,bool warm);
#define OMNI_LAUNCH_COMMANDS(C,H) \
    AMS_SF_METHOD_INFO(C,H,0,Result,Wake,(sf::Out<u32> out,u64 version,u64 abi),(out,version,abi))
AMS_SF_DEFINE_INTERFACE(ams::mitm::applet, ILauncherControl, OMNI_LAUNCH_COMMANDS, 0x4F524C42)

extern "C" void *__libnx_alloc(size_t n) { return std::malloc(n); }
extern "C" void *__libnx_aligned_alloc(size_t a,size_t n) { return std::aligned_alloc(a,n); }
extern "C" void __libnx_free(void *p) { std::free(p); }

namespace ams {
namespace {
using namespace mitm::applet;
constexpr auto HidName=sm::ServiceName::Encode("hid:sys");
struct Options {
    static constexpr size_t PointerBufferSize=0x1000,MaxDomains=0,MaxDomainObjects=0;
    static constexpr bool CanDeferInvokeRequest=false,CanManageMitmServers=true;
};
// The existing worker only publishes a request. Never launch a process
// or wait for the recorder on the thread serving the HOME menu.
constexpr u64 RunningCore=~u64(0),IdleCore=0;
constinit std::atomic<u64> wakeState{IdleCore};
constinit os::EventType requested;
class LauncherControl {
public:
    Result Wake(sf::Out<u32> out,u64 version,u64 abi) {
        u64 idle=IdleCore;
        const bool valid=abi==OMNI_LAUNCH_ABI && version!=RunningCore;
        const bool ok=valid && (version?wakeState.compare_exchange_strong(idle,version):wakeState.load()==IdleCore);
        if(ok && version) os::SignalEvent(&requested);
        out.SetValue(ok?OMNI_LAUNCH_ABI:0);
        R_SUCCEED();
    }
};
constinit sf::UnmanagedServiceObject<ILauncherControl,LauncherControl> control;
constexpr auto WakeName=sm::ServiceName::Encode(OMNI_LAUNCH_SERVICE);
class ProbeServer final : public sf::hipc::ServerManager<2,Options,6> {
    Result OnNeedsToAccept(int,Server *server) override {
        std::shared_ptr<::Service> original;
        sm::MitmProcessInfo client;
        server->AcknowledgeMitmSession(&original,&client);
        R_TRY(this->AcceptMitmImpl(server,
            sf::CreateSharedObjectEmplaced<IMappingProbe,MappingProbe>(decltype(original)(original),client),original));
        R_SUCCEED();
    }
};
ProbeServer manager;
alignas(os::ThreadStackAlignment) constinit u8 stack[16_KB];
constinit os::ThreadType worker;
alignas(os::MemoryPageSize) constinit u8 heap[1024_KB];
constinit MappingOwnership bootOwner{};
constinit os::SdkMutex bootLock;
bool bootHid=false;
unsigned preloadResult=MappingInactive;

// Use the launcher's existing mount. Never open files in a HOME request.
int readBootFile(FsFileSystem *sd,const char *path,void *dst,size_t capacity) {
    if(std::strncmp(path,"sdmc:/",6)!=0) return -1;
    FsFile f{};
    const auto rc=fsFsOpenFile(sd,path+5,FsOpenMode_Read,&f);
    if(R_FAILED(rc)) return rc==MAKERESULT(2,1)?0:-1;
    s64 size=0;
    u64 got=0;
    const bool ok=R_SUCCEEDED(fsFileGetSize(&f,&size)) && size>0 && u64(size)<=capacity &&
        R_SUCCEEDED(fsFileRead(&f,0,dst,size,FsReadOption_None,&got)) && got==u64(size);
    fsFileClose(&f);
    return ok?int(got):-1;
}
void finishBootMapping() {
    std::scoped_lock lk(bootLock);
    if(bootHid) hidsysExit();
    bootHid=false;
    bootOwner={};
}
// Serialize replacement against a final in-flight query from HOME.
constinit os::SdkMutex serviceLock;
constinit ::Service mappingService{};
constinit std::atomic<bool> mappingReady{};
void serve(void *) {
    while(auto *holder=manager.WaitSignaled()) static_cast<void>(manager.Process(holder));
}
Result startProbe() {
    bool taken=false;
    R_TRY(sm::mitm::HasMitm(&taken,HidName));
    if(taken) R_THROW(sm::ResultAlreadyRegistered());
    R_TRY(os::CreateThread(&worker,serve,nullptr,stack,sizeof(stack),32));
    R_TRY(manager.RegisterMitmServer<MappingProbe>(0,HidName));
    const Result wake=manager.RegisterObjectForServer(control.GetShared(),WakeName,2);
    if(R_FAILED(wake)) {
        static_cast<void>(sm::mitm::UninstallMitm(HidName));
        return wake;
    }
    os::SetThreadNamePointer(&worker,"OmniRec.Mapping");
    os::StartThread(&worker);
    R_SUCCEED();
}
}
namespace init {
    void InitializeSystemModule() {}
    void FinalizeSystemModule() {}
    void Startup() { InitializeAllocator(heap,sizeof(heap)); }
}
extern "C" bool LauncherLogging(FsFileSystem *sd) {
    char ini[omnirec::ini::ConfigBytes];
    omnirec::ini::Config config{};
    const int n=readBootFile(sd,omnirec::ini::file,ini,sizeof ini);
    return n>0 && omnirec::ini::decode({ini,size_t(n)},config) && config.logging;
}
extern "C" void PrepareBootMapping(FsFileSystem *sd) {
    char ini[omnirec::ini::ConfigBytes];
    omnirec::ini::Config config{};
    const int n=readBootFile(sd,omnirec::ini::file,ini,sizeof ini);
    MappingOwnership candidate{};
    MappingResult result=n==0?MappingInactive:MappingReadError;
    if(n>0 && omnirec::ini::decode({ini,size_t(n)},config)) {
        result=MappingInactive;
        if(config.recording.bindings.usesCapture())
            result=candidate.preload([sd](const char *file,void *buf,size_t cap){
                return readBootFile(sd,file,buf,cap);
            });
    }
    if(result==MappingCaptureOnly && R_FAILED(hidsysInitialize())) result=MappingUnavailable;
    std::scoped_lock lk(bootLock);
    preloadResult=result;
    if(result==MappingCaptureOnly) {
        bootOwner=candidate;
        bootHid=true;
    }
}
extern "C" bool ConnectMappingService() {
    // Once the recorder is enabled its live ownership is authoritative.
    {
        std::scoped_lock lk(serviceLock);
        if(mappingReady.exchange(false)) serviceClose(&mappingService);
        if(R_SUCCEEDED(smGetService(&mappingService,"omrec"))) mappingReady=true;
    }
    if(!mappingReady.load()) return false;
    finishBootMapping();
    return true;
}
extern "C" unsigned CheckCaptureMapping(u64 pad) {
    if(!mappingReady.load()) {
        std::scoped_lock lk(bootLock);
        if(!mappingReady.load())
            return bootHid?bootOwner.inspect(HidsysUniquePadId{pad}):MappingUnavailable;
    }
    std::scoped_lock lk(serviceLock);
    if(!mappingReady.load()) return MappingUnavailable;
    u32 result=MappingUnavailable;
    if(R_FAILED(serviceDispatchInOut(&mappingService,34,pad,result))) return MappingUnavailable;
    return result;
}
extern "C" void ReportMappingFailure(::Service *ctl) {
    // Preserve the wire layout for a resident launcher across a hot update.
    if(preloadResult!=MappingReadError && preloadResult!=MappingUnavailable) return;
    struct Payload { u64 fields[9]; } data{};
    data.fields[8]=preloadResult;
    static_cast<void>(serviceDispatchIn(ctl,33,data));
}
void Main() {
    if(R_FAILED(sm::Initialize())) return;
    os::InitializeEvent(&requested,false,os::EventClearMode_AutoClear);
    const Result rc=startProbe();
    if(R_SUCCEEDED(rc) && R_SUCCEEDED(pmdmntInitialize())) {
        // Only B can request a session. The HID server remains installed even
        // with auto-start disabled. Sleep until the next request, without polling.
        bool warm=false;
        for(;;) {
            os::WaitEvent(&requested);
            const u64 expected=wakeState.exchange(RunningCore);
            RunController(expected,warm);
            finishBootMapping();
            {
                std::scoped_lock lk(serviceLock);
                if(mappingReady.exchange(false)) serviceClose(&mappingService);
            }
            warm=true;
            wakeState=IdleCore;
        }
        pmdmntExit();
    }
    if(R_SUCCEEDED(rc)) {
        // Never drop an established HOME session on background shutdown.
        MappingProbe::closing=true;
        static_cast<void>(sm::UnregisterService(WakeName));
        bool installed=false;
        const auto port=manager.OmniPort(HidName);
        // Fence in-flight connection requests before checking the accept queue.
        if(R_SUCCEEDED(sm::mitm::HasMitm(&installed,HidName)) && installed) {
            while(R_SUCCEEDED(::svcWaitSynchronizationSingle(port,0)) || manager.OmniSessionCount())
                os::SleepThread(TimeSpan::FromMilliSeconds(100));
            static_cast<void>(sm::mitm::UninstallMitm(HidName));
        }
    }
    svc::ExitProcess();
}
}
