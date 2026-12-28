"""Run the resident launcher loop and version handshake with fake PM, HOME and IPC."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
early=(root/'sysmodules/omnirec-launch/source/early.cpp').read_text()
main=(root/'sysmodules/omnirec-launch/source/main.c').read_text()
wake=early[early.index('constexpr u64 RunningCore'):early.index('constinit sf::UnmanagedServiceObject')]
loop=early[early.index('        bool warm=false;'):early.index('        pmdmntExit();')]
run=main[main.index('int RunController('):]
with tempfile.TemporaryDirectory() as tmp:
    test=Path(tmp)/'launcher.cpp'
    test.write_text(r'''
#include <atomic>
#include <cassert>
#include <cstring>
#include <mutex>
#include "launcher_protocol.h"
#include "omni_version.h"
using u64=uint64_t; using u32=uint32_t; using u8=uint8_t;
using Result=int; using SmServiceName=int;
namespace sf {template<class T>struct Out { T* value; void SetValue(T x){*value=x;} };}
#define R_SUCCEED() return 0
#define R_SUCCEEDED(x) ((x)==0)
#define R_FAILED(x) ((x)!=0)
#define _Static_assert static_assert
namespace os { struct EventType {bool signaled=false;}; void SignalEvent(EventType* e){e->signaled=true;} }
'''+wake+r'''
u64 version(const char* text) {
    u64 raw=0;
    memcpy(&raw,text,strlen(text));
    return raw;
}
int launches=0,enables=0,closed=0,resumes=0,ctl=0,mappingService=1;
bool live=false,home=true;
std::atomic<bool> mappingReady{false};
std::mutex serviceLock;
int smEncodeName(const char*){return 1;}
bool Running(u64){return live;}
void Launcher(bool warm){assert(warm==(launches>0));++launches;live=true;}
#define tipcDispatchInOut(a,b,c,out) (out=1,0)
int smGetService(int*,const char*){return 0;}
void serviceClose(int* s){if(s==&mappingService) ++closed;}
bool mappingAvailable=true;
bool ConnectMappingService(){
    if(!mappingAvailable) return false;
    assert(!mappingReady.exchange(true));return true;
}
void ReportMappingFailure(int*){}
void finishBootMapping(){}
bool MappingSessionActive(){return home;}
void showHud(){assert(false);}
void svcSleepThread(u64){}
u64 actual=version(OMNI_VERSION);
u32 supported=OMNI_LAUNCH_ABI;
int serviceDispatchInOut(int*,int cmd,u64,u64& out){assert(cmd==30);out=actual;return 0;}
int serviceDispatchInOut(int*,int cmd,u32 in,u32& out){
    if(cmd==35){assert(in==OMNI_LAUNCH_ABI);out=supported;}
    else {assert(cmd==25 && in==1 && mappingReady);out=0;++enables;}
    return 0;
}
int serviceDispatchOut(int*,int cmd,u32& out){
    assert(cmd==27);
    if(live){live=false;out=0;return 0;}
    return 1; // the old core exited
}
'''+run+r'''
struct Finished{};
namespace os {
    void WaitEvent(EventType* e) {
        assert(!mappingReady && !live && wakeState==0);
        if(++resumes==4) throw Finished{};
        LauncherControl c;
        u32 ack=0;
        c.Wake({&ack},0,OMNI_LAUNCH_ABI);
        assert(ack==OMNI_LAUNCH_ABI && !e->signaled);
        actual=version(resumes==1?OMNI_VERSION:"0.9.76");
        c.Wake({&ack},actual,0);
        assert(!ack && !e->signaled);
        c.Wake({&ack},actual,OMNI_LAUNCH_ABI);
        assert(ack==OMNI_LAUNCH_ABI && e->signaled && wakeState==actual);
        e->signaled=false;
        c.Wake({&ack},actual,OMNI_LAUNCH_ABI);
        assert(!ack && !e->signaled);
    }
}
int main(){
    try {
'''+loop+r'''
    } catch(Finished&) {}
    assert(launches==3 && enables==3 && closed==3 && !mappingReady);
    assert(RunController(version("0.9.77"),true)==1 && enables==3);
    mappingAvailable=false;
    assert(RunController(actual,true)==1 && enables==3 && !mappingReady);
    supported=0;
    assert(RunController(actual,true)==1 && enables==3);
}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',root/'sysmodules/sys-omnirec/source',test,'-o',Path(tmp)/'run'],check=True)
    subprocess.run([Path(tmp)/'run'],check=True,timeout=5)
print("Resident launcher: HOME survives core exit, changed and same versions, duplicate wake, IPC mismatch and stale mapping sessions OK")
