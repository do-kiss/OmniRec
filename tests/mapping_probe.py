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
unsigned verdict=MappingUnavailable;
unsigned CheckCaptureMapping(u64 id){assert(id==12345);return verdict;}
'''+body+r'''
}
int main(){
    using Probe=ams::mitm::applet::MappingProbe;
    assert(Probe::ShouldMitm({{0x0100000000001000ULL}}));
    for(u64 other:{0x420000000524543AULL,0x0100000000001001ULL,0x0100000000010000ULL})
        assert(!Probe::ShouldMitm({{other}}));
    Probe probe;
    bool result=true;
    assert(probe.UsingCustom({&result},12345)==7 && result);
    result=false;
    assert(probe.AnyCustom({&result})==7 && !result);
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
}
''')
    subprocess.run(['c++','-std=c++20','-iquote',root/'common',cpp,'-o',Path(tmp)/'probe'],check=True)
    subprocess.run([Path(tmp)/'probe'],check=True)
print('HOME 1271 Capture-only override, 1272 pass-through and shutdown OK')
