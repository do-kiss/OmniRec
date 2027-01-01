"""Exercise production A and Y paths with a temporary SD root and simulated recorder."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'sysmodules/sys-omnirec/source'
overlay=root/'overlay/source'
code=(src/'recording_output.cpp').read_text()
core=(src/'main.cpp').read_text()
logger=(src/'logger.hpp').read_text()
vic=(src/'video_capture.cpp').read_text()
reasons=logger[logger.index('enum ViewerReason'):logger.index('void SetViewerReason')]
wait=core[core.index('const char *CaptureWaitStatus()'):core.index('    /* v0.7.24: "SFTG"')]
driver=vic[vic.index('static const char *ReadyDriver()'):vic.index('    void RunVicBlit(')]

switch=code[code.index('shortcut::Set shortcutConfig()'):code.index('void replayShortcutInput()')]
switch+=code[code.index('static bool backgroundBusy()'):code.index('static unsigned probeControllerLight(')]
switch+=code[code.index('uint32_t configure('):code.index('uint32_t liveSettings()')]
service=(src/'service.hpp').read_text().split('class ViManagerRootMitm :')[1]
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
#include "overlay_config.hpp"
#include "feedback_events.hpp"
unsigned probeControllerLight(unsigned slot){return slot==1?omnirec::feedback::ProbeAccepted:omnirec::feedback::ProbeRejected;}
using RecordingFile=omnirec::ini::OverlayFile;
bool logging=false,writing=false;
bool LogEnable(bool enabled){writing=enabled;return true;}
void LogSession(bool enabled){LogEnable(enabled);}
void LogBeginDrain(){}
void logUnloadMemory(const char*){}
using namespace omnirec;
std::atomic<uint32_t> settings{Default},countAlpha{20};
uint16_t timerSeconds=0;
std::atomic<bool> useMp4{false};std::atomic<uint8_t> recordedLayers{DefaultLayers};
std::atomic<uint8_t> gapStep{DefaultGapStep};
std::atomic<bool> suspended{};
std::atomic<uint64_t> shortcutBits{shortcut::Set{}.pack()};bool captureFailed=false;
namespace ams::mitm::applet { using ::settings; }
bool writable=true;
bool saveSettings(Preferences){return writable;}
struct {
    bool blocked=false,fail=false;
    int stops=0;
    bool active()const{return blocked;}
    bool wantsMapping()const{return blocked;}
    bool set(bool b,bool=false){
        if(fail && b)return false;
        if(!b)++stops;
        blocked=b;return true;
    }
} captureButton;
#include <cstring>
std::atomic<uint32_t> launchMask{},reservedKeys{};
namespace ams::drain { std::atomic<bool> ready{}; std::atomic<unsigned> connections{}; bool committed=false,closed=false; void request(bool disable){closed=disable;} }
std::mutex mutex;
std::atomic<bool> active{},pending{},g_tx_net{},keyRequest{true},background{true};
std::atomic<uint64_t> cancelledAt{};
std::atomic<unsigned> stopUntil{},menuCommand{},menuUntil{},finishScene{};
std::atomic<bool> menuSave{},dotLive{};
using u64=uint64_t;
unsigned clockMs=100,frames=0;
unsigned nowMs(){return clockMs;}
void LogLine(const char*){}
void menuFrame(){++frames;}
struct Recorder {
    struct Sink { char message[48]{}; unsigned previousBytes{}; unsigned position(){return 0;} void status(const char*){} } sink;
    uint8_t recordingId[16]{}; bool opened=false,waiting=false; unsigned height{};
} rec;
unsigned duration(){return 1;}
unsigned elapsed=0,available=0;
std::atomic<unsigned> g_live_fps_x10{};
using u32=uint32_t;
namespace drain=ams::drain;
std::atomic<u32> g_viewer_reason{};
bool connected=false, factory=false, systemDriver=false;
int sessions=0,probes=0;
struct SmUse {
    SmUse(){++sessions;}
    ~SmUse(){--sessions;}
    bool ok()const{return connected;}
};
bool DriverRegistered(const char* name){
    assert(sessions==1);
    ++probes;
    return !strcmp(name,"nvdrv:t") ? factory : systemDriver;
}
'''+driver+reasons+wait+switch+'''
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
bool TrackLoaderDisplay(){return trackLoaderDisplay();}
'''+gate+'''
int main(){
    using namespace omnirec;
    namespace fs=std::filesystem;
    sm::MitmProcessInfo loader{{TeslaProgramId},{},1},game{{0x0100000000010000ull},{},2};
    assert(!openingDisplay() && !ShouldMitm(loader) && ShouldMitm(game));
    pending=true; assert(ShouldMitm(loader)); pending=false;
    dotLive=true; assert(ShouldMitm(loader)); dotLive=false;
    stopUntil=500; assert(ShouldMitm(loader)); stopUntil=0;
    active=true; assert(ShouldMitm(loader));
    openingMenu(true);
    assert(!ShouldMitm(loader) && ShouldMitm(game));
    assert(openingDisplay() && frames==1);
    openingMenu(false);
    assert(!openingDisplay() && ShouldMitm(loader));
    openingMenu(true);
    assert(!ShouldMitm(loader) && ShouldMitm(game));
    clockMs=1600;
    assert(!openingDisplay() && frames==2 && ShouldMitm(loader));
    active=false;
    assert(!ShouldMitm(loader));
    clockMs=100;
    auto version=connectOverlay((uint64_t(0x1234)<<32)|0x8300);
    assert(!std::memcmp(&version,OMNI_VERSION,sizeof OMNI_VERSION));
    assert(launchMask==0x8300 && reservedKeys==0x1234);
    assert(connectOverlay(0)==version && launchMask==0x8300 && reservedKeys==0x1234);
    connectOverlay(0x8300);
    assert(launchMask==0x8300 && reservedKeys==0);
    auto bindings=shortcut::Set{};
    bindings.action[1]={2,shortcut::Long,3,2};
    assert(!configure(shortcut::request(bindings)));
    assert(shortcutBits==bindings.pack());
    bindings.action[1].key=1;
    assert(configure(shortcut::request(bindings))==4);
    bindings.action[1].key=2;
    bindings.action[0].key=12;
    assert(configure(shortcut::request(bindings))==2);
    active=suspended=true;
    rec.opened=rec.waiting=true; rec.sink.message[0]='P';
    auto held=snapshot();
    assert(held.active==1 && held.busy && paused(held) && held.status[0]=='P');
    assert(configure(Default)==1 && setBackground(0)==1);
    active=suspended=false; rec.opened=rec.waiting=false;
    assert(!configure(shortcut::request({})));
    static_assert(std::string_view(LAUNCH_DIR)=="sdmc:/atmosphere/contents/420000000524543B/flags");
    assert(flipBoot()==BootState::Error && background);
    fs::create_directories(fs::path(LAUNCH_DIR).parent_path());
    assert(bootState()==BootState::Off);
    feedback::event.store(0);
    assert(configure(feedback::ProbeLight|1)==feedback::ProbeAccepted);
    assert(configure(feedback::ProbeLight|9)==feedback::ProbeRejected);
    feedback::lightBusy.store(true);
    assert(configure(feedback::ProbeLight|1)==feedback::ProbeDeferred);
    feedback::lightBusy.store(false);
    const feedback::Effect cue{feedback::Short,70,feedback::Twice,1,7,2,feedback::EachSecond};
    assert(!configure(feedback::request(feedback::Countdown,cue,feedback::Preview)));
    assert(configure(feedback::ProbeLight|1)==feedback::ProbeDeferred);
    assert(feedback::previewing && ((feedback::event.load()>>29)&7)==countdown(settings.load()));
    assert(!configure(feedback::EndPreview) && !feedback::previewing);
    const feedback::Effect light{0,50,feedback::Breathe,1};
    assert(!configure(feedback::request(feedback::Running,light)));
    assert(feedback::profile.scenes[feedback::Running].pack()==light.pack());
    assert(configure(feedback::request(feedback::Running,{1,30,0,1}))==2);
    active=true;
    assert(configure(feedback::ProbeLight|1)==feedback::ProbeDeferred);
    feedback::notify(feedback::Start);
    assert(!configure(feedback::request(feedback::Countdown,cue,feedback::Preview)));
    assert(configure(feedback::request(feedback::Countdown,cue))==1);
    assert(!configure(feedback::EndPreview));
    assert((feedback::event.load()>>32)==light.pack());
    feedback::notify();
    active=false;
    assert(!configure(ini::LogOn) && logging && writing);
    assert(snapshot().enabled && !snapshot().active);
    assert(!ReadyDriver() && !sessions && !probes);
    connected=true;
    assert(!ReadyDriver() && !sessions && probes==2);
    systemDriver=true;
    assert(!strcmp(ReadyDriver(),"nvdrv:s") && !sessions && probes==4);
    factory=true;
    assert(!strcmp(ReadyDriver(),"nvdrv:t") && !sessions && probes==5);
    strcpy(rec.sink.message,"Recording");
    active=true;
    assert(!strcmp(snapshot().status,"Waiting for capture services"));
    drain::ready=true;
    g_viewer_reason=ViewerReason_Services;
    assert(!strcmp(snapshot().status,"Waiting for graphics driver"));
    g_viewer_reason=ViewerReason_Attach;
    assert(!strcmp(snapshot().status,"Cannot attach to process"));
    rec.opened=true;
    assert(!strcmp(snapshot().status,"Recording"));
    rec.waiting=true;
    g_viewer_reason=ViewerReason_NoMemory;
    assert(!strcmp(snapshot().status,"Waiting for applet memory"));
    g_viewer_reason=ViewerReason_None;
    assert(!strcmp(snapshot().status,"Waiting for keyframe"));
    active=false;
    pending=true;
    strcpy(rec.sink.message,"Preparing");
    assert(!strcmp(snapshot().status,"Preparing"));
    pending=false;
    strcpy(rec.sink.message,"Save failed");
    assert(!strcmp(snapshot().status,"Save failed"));
    rec.opened=rec.waiting=false;
    recordedLayers=0;
    assert(snapshot().enabled && !snapshot().videoFlags);
    recordedLayers=DefaultLayers;
    assert(!setBackground(false) && logging && writing);
    assert(!snapshot().enabled && snapshot().videoFlags==(DefaultLayers<<1));
    assert(!setBackground(true) && writing && snapshot().enabled);
    assert(!configure(ini::LogOff) && !logging && !writing);
    captureButton.stops=0;
    keyRequest=true;
    for(auto busy:{&active,&pending,&g_tx_net}){
        *busy=true;
        assert(setBackground(0)==1 && background && snapshot().enabled && snapshot().busy);
        assert(flipBoot()==BootState::On && background && *busy);
        assert(flipBoot()==BootState::Off && background && *busy);
        *busy=false;
    }
    stopUntil=101;
    assert(setBackground(0)==1 && background && snapshot().enabled && snapshot().busy);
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
    assert(!setBackground(1) && shortcutConfig().tapMask()==3 && captureButton.stops>=2);
    assert(captureButton.blocked && gapMs(gapStep)==180);
    auto comboOnly=shortcut::Set{};
    comboOnly.action[0].key=2;
    comboOnly.action[1].key=3;
    comboOnly.action[2].key=4;
    assert(!configure(shortcut::request(comboOnly)) && !captureButton.blocked);
    writable=false;
    assert(configure(shortcut::request({}))==3 && !captureButton.blocked && shortcutBits==comboOnly.pack());
    writable=true;
    captureButton.fail=true;
    assert(configure(shortcut::request({}))==5 && captureFailed && !captureButton.blocked);
    captureButton.fail=false;
    assert(!configure(shortcut::request({})) && captureButton.blocked && !captureFailed);
    assert(recordedLayers==DefaultLayers);
    for(unsigned i=0;i<LayerCount;i++) {
        assert(!configure(layerRequest(cap,VideoLayer(i),true)) && (recordedLayers&(1u<<i)));
        assert(!configure(layerRequest(cap,VideoLayer(i),false)) && !(recordedLayers&(1u<<i)));
    }
    assert(!configure(tapGapRequest(cap,14)) && gapStep==14 && shortcutConfig().tapMask()==3 && !recordedLayers);
    for(unsigned mask=0;mask<8;mask++) {
        auto mixed=shortcut::Set{};
        for(unsigned i=0;i<3;i++) if(!(mask&(1<<i))) mixed.action[i]=comboOnly.action[i];
        assert(!configure(shortcut::request(mixed)) && captureButton.blocked==bool(mask));
        assert(shortcutConfig().pack()==mixed.pack() && shortcutConfig().tapMask()==(mask>>1));
    }
    const auto swap=shortcut::Set{}.exchanged(0,2);
    const auto stops=captureButton.stops;
    assert(!configure(shortcut::request(swap)) && captureButton.stops==stops);
    assert(snapshot().captureStatus==3 && modeOf(snapshot().config)==Capture && !holdStep(snapshot().config));
    assert(!configure(formatRequest(cap,true)) && shortcutBits==swap.pack() && !holdStep(settings));
    assert(!configure(timer::request(30)) && snapshot().stopSeconds==30);
    assert(!configure(timer::request(14400)) && snapshot().stopSeconds==14400);
    assert(configure(timer::request(14401))==2 && snapshot().stopSeconds==14400);
    assert(!configure(timer::request(0)) && !snapshot().stopSeconds);
    assert(flipBoot()==BootState::Off && background);
    fs::create_directory(LAUNCH_FLAG);
    assert(flipBoot()==BootState::Error && fs::is_directory(LAUNCH_FLAG));
}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',src,'-I',overlay,test,'-o',Path(td)/'check'],check=True)
    subprocess.run([Path(td)/'check'],cwd=td,check=True)
print('Menu VI bypass, expiry, game capture, independent A/Y, all four states, busy locks, flag persistence and SD errors OK')
