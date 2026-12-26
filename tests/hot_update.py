"""Exercise the overlay's update decisions with real packages and simulated PM."""
from pathlib import Path
import os,tempfile,shutil,subprocess
root=Path(__file__).resolve().parents[1]
overlay=root/'overlay/source'
src=root/'stratosphere/sys-omnirec/source'
version=(root/'VERSION').read_text().strip()
main=(overlay/'main.cpp').read_text()
body=main[main.index('    void updateRuntime()'):main.index('    static u64 clockMs()')]
with tempfile.TemporaryDirectory() as temp:
    d=Path(temp)
    test=d/'update.cpp'
    test.write_text(r'''
#include "hot_update.hpp"
#include "features.hpp"
#include <cassert>
#include <string>
#include <iostream>
using u64=uint64_t;
using Result=int;
#define R_VALUE(x) (x)
#define MAKERESULT(m,d) ((m)|((d)<<9))
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
constexpr u64 Launcher=0x420000000524543Bull;
constexpr int CaptureFree=0;
Result app=MAKERESULT(15,1);
bool core=true,b=true,c=true,resident=false;
bool residentLauncher(bool wake){assert(!wake);return resident;}
int pmdmntGetApplicationProcessId(u64*){return app;}
bool processAbsent(u64 id){return id==Launcher?!b:!c;}
bool coreAbsent(){return !core;}
const char* tr(const char* s){return s;}
std::string formatLabel(const char*,std::string n){return n;}
std::string moduleLabel(){return OMNI_VERSION;}
struct Menu {
    bool previous=true,online=true,restartAfterExit=false,absent=false,attemptedRestart=false;
    bool requestPending=false,saveStart=false,updateError=false,packagesReady=false;
    int conflict=0,stops=0,starts=0;
    u64 nextPackageCheck=0,releaseSince=0,connectingSince=0,time=50;
    std::string updateStatus,liveVersion="0.9.27",moduleName;
    omnirec::Info info{};
    u64 clockMs(){return time;}
    void notice(const char*){updateError=true;}
    void switchBackground(bool on,bool upgrade=false){
        if(on){assert(coreAbsent() && (!b || resident) && !c);++starts;}
        else {++stops;info.enabled=false;restartAfterExit=upgrade;}
    }
'''+body+'''
};
int main(int argc,char** argv) {
    using namespace omnirec::update;
    assert(supportsReload("0.9.27") && supportsReload("0.9.23"));
    assert(!supportsReload(OMNI_VERSION) && !supportsReload("0.9.65") &&
           !supportsReload("0.9.2x") && !supportsReload("0.9.22"));
    Menu m;
    m.info.enabled=1;
    if(argc==2) {
        assert(!installed());
        m.updateRuntime();
        assert(m.updateError && !m.stops && !m.starts);
        return 0;
    }
    assert(installed());
    for(int active:{1,2}) {m.info.active=active;m.updateRuntime();assert(!m.stops);}
    m.info.active=0;
    m.info.busy=1;m.updateRuntime();assert(!m.stops);
    m.info.busy=0;
    app=0;m.updateRuntime();assert(!m.stops && m.updateStatus=="Close game to update");
    app=99;m.updateRuntime();assert(!m.stops && m.updateError);
    app=MAKERESULT(15,1);m.updateRuntime();
    assert(m.stops==1 && m.restartAfterExit && !m.starts);
    m.info.connections=3;
    m.updateRuntime();assert(m.updateStatus=="3" && !m.starts);
    m.online=m.previous=false;m.absent=true;
    m.updateRuntime();assert(!m.starts);
    core=false;m.updateRuntime();assert(!m.starts);
    b=false;m.updateRuntime();assert(!m.starts);
    c=false;m.updateRuntime();m.updateRuntime();
    assert(m.starts==1 && m.stops==1 && !m.restartAfterExit);
    b=true;
    Menu missing;missing.liveVersion="0.9.63";
    std::strcpy(missing.info.status,"Recording");
    missing.info.active=1;missing.updateRuntime();
    assert(missing.info.enabled && !missing.stops);
    missing.info={};std::strcpy(missing.info.status,"Ready");missing.updateRuntime();
    assert(missing.stops==1 && missing.restartAfterExit);
    Menu parked;parked.liveVersion="0.9.63";
    std::strcpy(parked.info.status,"Module off");parked.updateRuntime();
    assert(!parked.info.enabled && !parked.stops && !parked.starts);
    Menu legacy;legacy.liveVersion="0.9.54";legacy.info.enabled=0;
    legacy.updateRuntime();legacy.time+=3100;legacy.updateRuntime();
    assert(legacy.updateError && !legacy.starts && !legacy.stops);
    Menu warm;warm.previous=false;warm.online=false;warm.restartAfterExit=true;
    warm.absent=true;warm.updateRuntime();assert(!warm.starts);
    resident=true;warm.updateRuntime();warm.updateRuntime();
    assert(warm.starts==1 && !warm.restartAfterExit);
    Menu disabled;disabled.updateRuntime();assert(!disabled.starts && !disabled.stops);
    Menu blocked;blocked.restartAfterExit=true;blocked.previous=false;blocked.absent=true;
    blocked.conflict=1;blocked.updateRuntime();assert(!blocked.starts);
}
''')
    exe=d/'update'
    subprocess.run(['c++','-std=c++20','-I',src,'-I',overlay,test,'-o',exe],check=True)
    def run(*args):subprocess.run([exe,*args],cwd=d,check=True)
    paths=['420000000524543'+suffix for suffix in 'ABC']
    built=[root/'stratosphere/sys-omnirec/out/nintendo_nx_arm64_armv8a/release/sys-omnirec.nsp',
           root/'launcher/omnirec-launch.nsp',root/'donor/omnirec-donor.nsp']
    for tid,source in zip(paths,built):
        p=d/'sdmc:/atmosphere/contents'/tid/'exefs.nsp'
        p.parent.mkdir(parents=True)
        shutil.copyfile(source,p)
    run()
    for tid in paths:
        p=d/'sdmc:/atmosphere/contents'/tid/'exefs.nsp'
        full=p.read_bytes()
        p.write_bytes(full[:-1]);run('truncated')
        if os.environ.get('OMNI_PREVIOUS'):
            old=Path(os.environ['OMNI_PREVIOUS'])/'atmosphere/contents'/tid/'exefs.nsp'
            shutil.copyfile(old,p);run('mixed')
        p.write_bytes(full)
    run()
print('Hot update: active/busy/game waits, PM errors, A/B/C exit order, one restart, disabled state, conflicts and incomplete packages OK')
