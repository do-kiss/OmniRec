"""Check HOME-only routing and selective handling of only Capture-only 1271 requests."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]
src=root/'sysmodules/omnirec-launch/source'
header=(src/'mapping_probe.hpp').read_text()
body=header[header.index('namespace ams::mitm::applet'):header.index('    static_assert')]
with tempfile.TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'probe.cpp'
    cpp.write_text(r'''
#include "mapping_result.h"
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
using u64=uint64_t;
using Result=int;
#define R_THROW(x) return (x)
#define R_SUCCEED() return 0
namespace ams {
namespace sf {struct MitmServiceImplBase{};template<typename T>struct Out{T* ptr;void SetValue(T v){*ptr=v;}};}
namespace ncm {namespace SystemAppletId {constexpr struct Id{u64 value;} Qlaunch{0x0100000000001000ULL};}}
namespace sm {
    struct MitmProcessInfo {ncm::SystemAppletId::Id program_id;};
    namespace mitm {constexpr int ResultShouldForwardToSession(){return 7;}}
}
}
u64 tick=1000000;
u64 armGetSystemTick(){return tick;}
u64 armTicksToNs(u64 v){return v;}
std::string logLine;
unsigned verdict=MappingUnavailable;
unsigned CheckCaptureMapping(u64 id){assert(id==12345);return verdict;}
void MappingCounts(unsigned opens,unsigned per,unsigned any,u64 lp,u64 la,u64 decision){
    if(per>1){ assert((decision>>32)==1 && unsigned(decision)==MappingInactive);return; }
    assert(opens==1 && per==1 && any==1 && lp==1 && la==2);
    logLine="reported";
}
'''+body+r'''
}
int main(){
    using Probe=ams::mitm::applet::MappingProbe;
    assert(Probe::ShouldMitm({{0x0100000000001000ULL}}));
    for(u64 other:{0x420000000524543AULL,0x0100000000001001ULL,0x0100000000010000ULL})
        assert(!Probe::ShouldMitm({{other}}));
    Probe probe;
    Probe::connected();
    bool result=true;
    assert(probe.UsingCustom({&result},12345)==7 && result);
    tick=2000000;
    result=false;
    assert(probe.AnyCustom({&result})==7 && !result);
    assert(logLine.empty());
    Probe::report();
    assert(logLine=="reported");
    for(verdict=MappingUnavailable;verdict<=MappingDisconnected;verdict++) {
        result=true;
        int rc=probe.UsingCustom({&result},12345);
        if(verdict==MappingCaptureOnly) assert(!rc && !result);
        else assert(rc==7 && result);
        result=true;
        assert(probe.AnyCustom({&result})==7 && result);
    }
    Probe::closing=true;
    verdict=MappingCaptureOnly;
    assert(probe.UsingCustom({&result},12345)==7 && result);
    Probe::report();
}
''')
    subprocess.run(['c++','-std=c++20','-iquote',root/'common',cpp,'-o',Path(tmp)/'probe'],check=True)
    subprocess.run([Path(tmp)/'probe'],check=True)
print('HOME 1271 Capture-only override, 1272 pass-through and shutdown OK')
