"""Exercise production A and Y paths with a temporary SD root and simulated recorder."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'stratosphere/sys-omnirec/source'
overlay=root/'overlay/source'
code=(src/'applet_mitm_net.cpp').read_text()
switch=code[code.index('static bool backgroundBusy()'):code.index('Info snapshot()')]
switch+=code[code.index('uint32_t configure('):code.index('uint32_t liveSettings()')]
service=(src/'applet_mitm_service.hpp').read_text().split('class ViManagerRootMitm :')[1]
gate=service[service.index('static bool ShouldMitm'):service.index('public:',service.index('static bool ShouldMitm'))]
main=(overlay/'main.cpp').read_text()
launch=main[main.index('void switchBackground('):main.index('omnirec::Info info{};',main.index('void switchBackground('))]
assert 'LAUNCH_FLAG' not in launch and 'flipBoot' not in launch
with tempfile.TemporaryDirectory() as td:
    test=Path(td)/'switch.cpp'
    test.write_text('''
#include <atomic>
#include <cassert>
#include <mutex>
#include <cstdint>
#include <filesystem>
#include "autostart.hpp"
#include "omni_version.h"
#include "menu.hpp"
using namespace omnirec;
std::atomic<uint32_t> settings{Default},countAlpha{20};
std::atomic<bool> useMp4{false};
std::atomic<uint8_t> gapStep{DefaultGapStep};
std::atomic<uint8_t> replayMode{1};bool captureFailed=false;
namespace ams::mitm::applet { using ::settings; }
bool writable=true;
bool saveSettings(Preferences){return writable;}
struct {
    bool blocked=false,fail=false;
    int stops=0;
    bool active()const{return blocked;}
    bool set(bool b,bool=false){
        if(fail && b)return false;
        if(!b)++stops;
        blocked=b;return true;
    }
} captureButton;
#include <cstring>
std::atomic<uint32_t> launchMask{},reservedKeys{};
namespace ams::drain { bool committed=false,closed=false; void request(bool disable){closed=disable;} }
std::mutex mutex;
std::atomic<bool> active{},pending{},g_tx_net{},keyRequest{true},background{true};
std::atomic<unsigned> stopUntil{},menuCommand{},menuUntil{},finishScene{};
std::atomic<bool> menuSave{};
using u64=uint64_t;
unsigned clockMs=100,frames=0;
unsigned nowMs(){return clockMs;}
void LogLine(const char*){}
void menuFrame(){++frames;}
struct Recorder { struct Sink { void status(const char*){} } sink; } rec;
'''+switch+'''
constexpr u64 TeslaProgramId=0x420000000007E51Aull;
namespace sm {
struct MitmProcessInfo {
    struct {u64 value;} program_id;
    struct {bool IsHbl() const {return false;}} override_status;
    u64 process_id;
};
}
bool IsLibraryApplet(u64){return false;}
bool IsRunningApplication(u64){return false;}
std::atomic<bool> g_ui_vi_mitm{false},g_ovl_vi_mitm{true};
bool g_ui_stream_armed=false;
bool IsOmniMenuOpening(){return openingDisplay();}
'''+gate+'''
int main(){
    using namespace omnirec;
    namespace fs=std::filesystem;
    sm::MitmProcessInfo loader{{TeslaProgramId},{},1},game{{0x0100000000010000ull},{},2};
    assert(!openingDisplay() && ShouldMitm(loader));
    openingMenu(true);
    assert(!ShouldMitm(loader) && ShouldMitm(game));
    assert(openingDisplay() && frames==1);
    openingMenu(false);
    assert(!openingDisplay() && ShouldMitm(loader));
    openingMenu(true);
    assert(!ShouldMitm(loader) && ShouldMitm(game));
    clockMs=1600;
    assert(!openingDisplay() && frames==2 && ShouldMitm(loader));
    clockMs=100;
    auto version=connectOverlay((uint64_t(0x1234)<<32)|0x8300);
    assert(!std::memcmp(&version,OMNI_VERSION,sizeof OMNI_VERSION));
    assert(launchMask==0x8300 && reservedKeys==0x1234);
    assert(connectOverlay(0)==version && launchMask==0x8300 && reservedKeys==0x1234);
    connectOverlay(0x8300);
    assert(launchMask==0x8300 && reservedKeys==0);
    static_assert(std::string_view(LAUNCH_DIR)=="sdmc:/atmosphere/contents/420000000524543B/flags");
    assert(flipBoot()==BootState::Error && background);
    fs::create_directories(fs::path(LAUNCH_DIR).parent_path());
    assert(bootState()==BootState::Off);
    for(auto busy:{&active,&pending,&g_tx_net}){
        *busy=true;
        assert(setBackground(0)==1 && background);
        assert(flipBoot()==BootState::On && background && *busy);
        assert(flipBoot()==BootState::Off && background && *busy);
        *busy=false;
    }
    stopUntil=101;
    assert(setBackground(0)==1 && background);
    assert(flipBoot()==BootState::On && background);
    stopUntil=100;
    assert(!setBackground(0) && ams::drain::closed && !background && !keyRequest && bootState()==BootState::On);
    assert(flipBoot()==BootState::Off && !background);
    ams::drain::committed=true;
    assert(setBackground(1)==2 && !background);
    ams::drain::committed=false;
    assert(!setBackground(1) && !ams::drain::closed && background && bootState()==BootState::Off);
    assert(flipBoot()==BootState::On && background);
    assert(!setBackground(0));
    const auto cap=withMode(Default,Capture);
    assert(!setBackground(1) && replayMode==1 && captureButton.stops>=2);
    assert(captureButton.blocked && gapMs(gapStep)==180);
    assert(!configure(withMode(cap,2)) && !captureButton.blocked);
    writable=false;
    assert(configure(cap)==3 && !captureButton.blocked && replayMode==1);
    writable=true;
    captureButton.fail=true;
    assert(configure(cap)==5 && captureFailed && !captureButton.blocked);
    captureButton.fail=false;
    assert(!configure(cap) && captureButton.blocked && !captureFailed);
    assert(!configure(tapGapRequest(cap,14)) && gapStep==14 && replayMode==1);
    assert(!configure(withHoldStep(cap,0)) && !captureButton.blocked);
    assert(!configure(cap) && captureButton.blocked);
    assert(!configure(withMode(cap,2)) && !captureButton.blocked && replayMode==1);
    assert(!configure(cap) && captureButton.blocked);
    for(unsigned mode:{0u,1u,2u}) {
        assert(!configure(replayRequest(cap,mode)) && captureButton.blocked && replayMode==mode);
        assert(!configure(withMode(cap,2)) && !captureButton.blocked && replayMode==mode);
    }
    assert(flipBoot()==BootState::Off && background);
    fs::create_directory(LAUNCH_FLAG);
    assert(flipBoot()==BootState::Error && fs::is_directory(LAUNCH_FLAG));
}
''')
    subprocess.run(['c++','-std=c++20','-I',src,'-I',overlay,test,'-o',Path(td)/'check'],check=True)
    subprocess.run([Path(td)/'check'],cwd=td,check=True)
print('Menu VI bypass, expiry, game capture, independent A/Y, all four states, busy locks, flag persistence and SD errors OK')
