"""Run the resident launcher loop and version handshake with fake PM, HOME and IPC."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
early=(root/'launcher/source/early.cpp').read_text()
main=(root/'launcher/source/main.c').read_text()
wake=early[early.index('constexpr u64 RunningCore'):early.index('constinit sf::UnmanagedServiceObject')]
loop=early[early.index('        u64 expected=0;'):early.index('        pmdmntExit();')]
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
void ConnectMappingService(){assert(!mappingReady.exchange(true));}
void ReportMappingProbe(int*){}
void finishBootMapping(){}
bool MappingSessionActive(){return home;}
void showHud(){assert(false);}
void svcSleepThread(u64){}
u64 actual=version(OMNI_VERSION);
u32 supported=OMNI_LAUNCH_ABI;
int serviceDispatchInOut(int*,int cmd,u64,u64& out){assert(cmd==30);out=actual;return 0;}
int serviceDispatchInOut(int*,int cmd,u32 in,u32& out){
    if(cmd==35){assert(in==OMNI_LAUNCH_ABI);out=supported;}
    else {assert(cmd==25 && in==1);out=0;++enables;}
    return 0;
}
int serviceDispatchOut(int*,int cmd,u32& out){
    assert(cmd==27);
    if(live){live=false;out=0;return 0;}
    return 1; // the old core exited
}
'''+run+r'''
struct TimeSpan {static int FromMilliSeconds(int x){return x;}};
namespace os {
    void SleepThread(int) {
        assert(!mappingReady && !live);
        if(++resumes==3) {home=false;return;}
        LauncherControl b;
        u32 ack=0;
        b.Wake({&ack},0,OMNI_LAUNCH_ABI);
        assert(ack==OMNI_LAUNCH_ABI && wakeState==0);
        actual=version("0.9.65");
        b.Wake({&ack},actual,0);
        assert(!ack && wakeState==0);
        b.Wake({&ack},actual,OMNI_LAUNCH_ABI);
        assert(ack==OMNI_LAUNCH_ABI && wakeState==actual);
        b.Wake({&ack},actual,OMNI_LAUNCH_ABI);
        assert(!ack);
    }
}
int main(){
    int rc=0;
'''+loop+r'''
    assert(launches==3 && enables==3 && closed==3 && !mappingReady);
    assert(RunController(version("0.9.66"),true)==1 && enables==3);
    supported=0;
    assert(RunController(actual,true)==1 && enables==3);
}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'stratosphere/sys-omnirec/source',test,'-o',Path(tmp)/'run'],check=True)
    subprocess.run([Path(tmp)/'run'],check=True,timeout=5)
print("Resident launcher: HOME survives core exit, changed and same versions, duplicate wake, IPC mismatch and stale mapping sessions OK")
