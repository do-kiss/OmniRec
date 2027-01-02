"""Run the real query gates, registration, unload and retry paths with fake Horizon calls."""
import subprocess,tempfile
from pathlib import Path
src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
text=(src/'recording_output.cpp').read_text()
body=text[text.index('bool processGone('):text.index('void poll(void *')]
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)
    (path/'stratosphere.hpp').write_text(r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <mutex>
#include <memory>
#include <iterator>
#include <string_view>
using u64=uint64_t;
using Result=int;
#define R_SUCCEEDED(x) ((x)==0)
#define R_FAILED(x) ((x)!=0)
#define R_TRY(x) do { if(x) return 1; } while(0)
#define R_SUCCEED() return 0
#define AMS_ABORT_UNLESS(x) assert(x)
int port[3]={0,1,1}, pmB=2, pmC=2;
int svcWaitSynchronizationSingle(int p,int timeout){assert(!timeout);return port[p];}
namespace ams {
namespace os {using NativeHandle=int;struct ProcessId{};}
namespace ncm {struct ProgramId{u64 id;};}
namespace pm {
struct ResultProcessNotFound {static bool Includes(int r){return r==2;}};
namespace dmnt {int GetProcessId(os::ProcessId*,ncm::ProgramId tid){return (tid.id&15)==11?pmB:pmC;}}
}
namespace svc {
bool exited=false;
void ExitProcess(){exited=true;}
struct ResultTimedOut {static bool Includes(int r){return r==1;}};
}
namespace sm {
struct ServiceName{const char *name;static constexpr ServiceName Encode(const char*s){return {s};}};
struct MitmProcessInfo{};
struct ResultNotRegistered{static bool Includes(int r){return r==3;}};
int unreg=0;
int UnregisterService(ServiceName n){
    assert(std::string_view(n.name)==(unreg++?"omrec":"omrec:s"));return 0;
}
namespace mitm {
bool ok=false;
int tries[3]={};
int HasMitm(bool *out,ServiceName){*out=ok;return 0;}
int UninstallMitm(ServiceName n){
    int i=*n.name-'0';
    return ++tries[i]==1 && i==1?4:0;
}
}
}
}
''')
    f=path/'drain.cpp'
    f.write_text(r'''
#include "drain.hpp"
namespace ams::mitm::applet {
struct SmUse {bool ok(){return true;}};
int g_pmdmnt_rc=0;
bool idle=true;
bool DonorIdle(){return idle;}
#define LogLine(...) ((void)0)
void LogWriteHeldNow(){}
bool ended=false;
void LogEndSession(){ended=true;}
void logUnloadMemory(const char*){}
std::mutex mutex;
bool active=false, pending=false,background=false,dotLive=false;
std::atomic<unsigned> menuCommand{},g_tx_net{};
'''+body+r'''
struct Interface {static bool ShouldMitm(const sm::MitmProcessInfo&){return true;}};
struct Manager {
    unsigned live=0;
    bool reopen=false;
    template<class T> int RegisterMitmServer(int i,sm::ServiceName){return i==3;}
    int OmniPort(sm::ServiceName n){return *n.name-'0';}
    size_t OmniSessionCount(){
        if(reopen){drain::request(false);drain::request(true);reopen=false;}
        return live;
    }
};
void test(){
    Manager m;
    assert(!drain::install<Interface>(m,1,{"1"}));
    assert(!drain::install<Interface>(m,2,{"2"}));
    assert(drain::install<Interface>(m,3,{"3"}));
    assert(drain::used==2);
    assert(drain::Gate<Interface>::ShouldMitm({}));
    drain::ready=true;
    pollUnload(500);
    assert(!drain::committed);
    drain::request(true);
    assert(!drain::Gate<Interface>::ShouldMitm({}));
    pollUnload(1000);
    assert(!drain::committed);
    sm::mitm::ok=true;
    u64 now=4000;
    auto step=[&](u64 delta=500){now+=delta;pollUnload(now);};
    port[1]=0;
    step();
    assert(drain::connections==1);
    port[1]=1;m.live=3;
    step();
    assert(drain::connections==3);
    drain::request(false);
    assert(drain::Gate<Interface>::ShouldMitm({}));
    m.live=0;
    step();
    drain::request(true);
    m.reopen=true;
    step();
    port[2]=9;step();port[2]=1;
    pmB=0;step(3100);pmB=2;
    pmC=4;step();pmC=2;
    idle=false;step();idle=true;
    g_tx_net=1;step();g_tx_net=0;
    assert(!drain::committed && !sm::mitm::tries[2]);
    pmC=0; drain::reconnectable=true;
    dotLive=true;step();assert(!drain::committed);
    dotLive=false;step();
    assert(drain::committed && !svc::exited && !sm::unreg);
    step(3100);
    assert(ended && svc::exited && sm::unreg==2);
    assert(sm::mitm::tries[1]==2 && sm::mitm::tries[2]==1);
}
}
int main(){ams::mitm::applet::test();}
''')
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',path,'-I',src,f,'-o',path/'test'],check=True)
    subprocess.run([path/'test'],check=True)
print('Unload gates, SM fence, pending accepts, shared pools, rapid reopen, PM failures and partial teardown OK')
