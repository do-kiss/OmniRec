// OmniRec, GPL-2.0. Replace Frame Tap's network transport in the build copy.
// No listener, beacon or socket. One producer, synchronous buffered SD output.
#include "applet_mitm_net.hpp"
#include "applet_mitm_audio.hpp"
#include "applet_mitm_overlay.hpp"
#include "applet_mitm_log.hpp"
#include "applet_mitm_nv.hpp"
#include "control.h"
#include "omni_ini.hpp"
#include "timestamps.hpp"
#include "hooks.hpp"
#include "menu.hpp"
#include "countdown.hpp"
#include "applet_mitm_armfile.hpp"
#include "applet_mitm_sm.hpp"
#include "omni_version.h"
#include "capture_button.hpp"
#include "hud_language.h"
#include "drain.hpp"
#include "applet_mitm_donor.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ams::mitm::applet {
constinit bool g_net_armed=false;
constinit std::atomic<bool> g_tx_net{false},g_net_wired{true};

struct Storage {
    fs::FileHandle file{};
    s64 offset{};
    size_t fill{};
    unsigned serial{};
    bool numbered{};
    char stamp[32]{}, message[48]{};
    omnirec::names::Stem prefix{};
    unsigned rule{},copy{};
    u64 started{}, previousBytes{};
    bool mp4=false;
    void reset(unsigned preset,bool useMp4) {
        mp4=useMp4;
        rule=omnirec::names::style(preset)|(preset&omnirec::names::NoPrefix); copy=serial=0; numbered=false; prefix[0]=0;
        started=previousBytes=offset=fill=0;
        stamp[0]=0;
    }
    omnirec::dates::Stamp startTime{};
    static omnirec::dates::Stamp clockNow() {
        omnirec::dates::Stamp value{};
        SmUse sm;
        if(!sm.ok() || R_FAILED(timeInitialize())) return value;
        u64 posix=0;
        TimeCalendarTime ct{};
        TimeCalendarAdditionalInfo zone{};
        if(R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock,&posix)) &&
           R_SUCCEEDED(timeToCalendarTimeWithMyRule(posix,&ct,&zone)))
            value.set(posix,ct.year,ct.month,ct.day,ct.hour,ct.minute,ct.second,zone.offset);
        timeExit();
        return value;
    }
    alignas(4096) u8 buffer[192*1024]{};

    void status(const char *msg) {
        std::snprintf(message,sizeof message,"%s",msg);
    }
    using Path=char[128];
    void filePath(Path& path,const char* base,unsigned part) {
        omnirec::names::Filename name{};
        omnirec::names::filename(name,base,part,mp4);
        std::snprintf(path,sizeof path,ROOT "/%s",name);
    }
    bool exists(const char* base,unsigned part) {
        Path path{};
        filePath(path,base,part);
        fs::DirectoryEntryType type;
        return R_SUCCEEDED(fs::GetEntryType(&type,path));
    }
    bool renamePart(const char* from,unsigned src,const char* to,unsigned dst) {
        Path oldPath{},newPath{};
        filePath(oldPath,from,src);
        filePath(newPath,to,dst);
        return R_SUCCEEDED(fs::RenameFile(oldPath,newPath));
    }
    bool open() {
        startTime=clockNow();
        if(!serial && startTime.posix) omnirec::names::dateDigits(stamp,startTime.iso);
        Path path{};
        if(!serial) {
            // Reserve a free basename before recording, including the first split.
            do {
                if(!omnirec::names::initialStem(prefix,rule,stamp,copy++)) return false;
            } while(exists(prefix,0) || exists(prefix,1) || exists(prefix,2));
        }
        filePath(path,prefix,serial?serial+1:0);
        if(R_FAILED(fs::CreateFile(path,0))) return false;
        if(R_FAILED(fs::OpenFile(&file,path,fs::OpenMode_Write|fs::OpenMode_AllowAppend))) {
            // Only this newly created, still-empty file belongs to this attempt.
            static_cast<void>(fs::DeleteFile(path));
            return false;
        }
        ++serial;
        if(!started) started=armGetSystemTick();
        previousBytes+=position();
        fill=offset=0;
        return true;
    }
    bool finishNames(unsigned preset,const omnirec::dates::Stamp& end,u64 ms) {
        using namespace omnirec::names;
        if(serial>1 && !numbered) return false;
        if(basis(preset)==Start) return true;
        char digits[32]{};
        if(basis(preset)==Duration) durationDigits(digits,ms);
        else if(basis(preset)==Range) {
            if(!end.posix || !rangeDigits(digits,stamp,end.iso)) return false;
        }
        else if(end.posix) dateDigits(digits,end.iso);
        else return false;
        auto move=[this](const char *from,const char *to,unsigned index) {
            return renamePart(from,index,to,index);
        };
        return finalize(prefix,serial,preset,digits,[this](const char *b,unsigned i){return exists(b,i);},move);
    }
    uint64_t position() const { return offset+fill; }
    bool drain() {
        if(!fill) return true;
        if(R_FAILED(fs::WriteFile(file,offset,buffer,fill,fs::WriteOption::None))) return false;
        // The first file stays unnumbered until the second has data on disk.
        // A naming error must never interrupt the video stream.
        if(serial==2 && !offset) numbered=renamePart(prefix,0,prefix,1);
        offset+=fill; fill=0;
        return true;
    }
    bool append(const void *ptr,size_t n) {
        auto p=static_cast<const u8 *>(ptr);
        while(n) {
            const size_t chunk=std::min(n,sizeof(buffer)-fill);
            std::memcpy(buffer+fill,p,chunk);
            fill+=chunk; p+=chunk; n-=chunk;
            if(fill==sizeof(buffer) && !drain()) return false;
        }
        return true;
    }
    bool flush() { return drain() && R_SUCCEEDED(fs::FlushFile(file)); }
    bool patchEnd(uint64_t at,const unsigned char* data,size_t n) {
        return drain() && R_SUCCEEDED(fs::WriteFile(file,at,data,n,fs::WriteOption::None));
    }
    bool close() {
        bool ok=flush();
        fs::CloseFile(file);
        return ok;
    }
};
}
using Sink=ams::mitm::applet::Storage;
#include "recorder.hpp"

namespace ams::mitm::applet {
namespace {
constinit nxrec::Recorder rec{};
constinit std::atomic<u64> audioSession{0};
constinit os::SdkMutex mutex;
constinit std::atomic<bool> background{false};
constinit std::atomic<u32> menuCommand{0};
// The stop source owns the result, even if its display closes during I/O.
constinit std::atomic<bool> menuSave{false},menuWatching{false};
constinit std::atomic<u64> lastControllerPoll{0};
constinit std::atomic<u32> hudLanguage{0};
constinit std::atomic<bool> active{false};
constinit size_t sent=0;
constinit std::atomic<u8> replayMode{1};
constinit std::atomic<u8> gapStep{omnirec::DefaultGapStep};
constinit bool captureFailed=false;
constinit std::atomic<bool> useMp4{false};
constinit std::atomic<u8> recordedLayers{omnirec::DefaultLayers};
constinit std::atomic<u32> countAlpha{omnirec::DefaultCountdownAlpha};
constinit std::atomic<u32> settings{omnirec::Default},current{omnirec::Default};
constinit std::atomic<bool> keyRequest{false};
constinit std::atomic<bool> dotWanted{false},dotLive{false},pending{false};
constinit std::atomic<u64> firstFrameMs{0},stopUntil{0};
constinit std::atomic<u32> finalSeconds{0},finishScene{0},finishStyle{0};
constinit omnirec::CountdownClock deadline{};
// Publish the original ring and its start tick together. The two clients
// sample the same animation even when the user changes UI mid-transition.
constinit std::atomic<u64> cancelledAt{0};
constinit std::atomic<u64> menuUntil{0};
// A launcher already connected before the VI hook cannot report a final
// transparent frame. Suppress its indicator until another combo or a new VI session.
enum class Session { Cold, Suppressed, Tracked };
constinit std::atomic<Session> session{Session::Cold};
constinit std::atomic<u32> reservedKeys{0};
constinit std::atomic<u32> launchMask{omnirec::UltraDefault};
u64 nowMs() { return armTicksToNs(armGetSystemTick())/1000000; }
void reserveMenu(u64 until) {
    u64 old=menuUntil.load();
    while(old<until && !menuUntil.compare_exchange_weak(old,until)) {}
}
bool menuVisible(u64 now) {
    return now<menuUntil.load();
}
bool countdownReady(u64 now) {
    deadline.expire(now);
    return now>=deadline.until(now);
}
void loadLaunchMask() {
    static char ini[8192];
    for(auto path:{"sdmc:/config/ultrahand/config.ini","sdmc:/config/tesla/config.ini"}) {
        fs::FileHandle f;
        if(R_FAILED(fs::OpenFile(&f,path,fs::OpenMode_Read))) continue;
        size_t n=0;
        bool ok=R_SUCCEEDED(fs::ReadFile(&n,f,0,ini,sizeof ini));
        fs::CloseFile(f);
        char value[96]{};
        if(ok && std::strcmp(path,"sdmc:/config/ultrahand/config.ini")==0)
            hudLanguage=armfile::IniValue(ini,n,"default_lang",value,sizeof value)?omniLanguage(value):0;
        if(ok && armfile::IniValue(ini,n,"key_combo",value,sizeof value)) {
            if(u32 v=omnirec::combo(value)) { launchMask=v; return; }
        }
    }
    launchMask=omnirec::UltraDefault;
}
constinit u64 available=0, elapsed=0;
struct RecordingFile {
    static void prepare() {
        static_cast<void>(fs::CreateDirectory("sdmc:/config"));
        static_cast<void>(fs::CreateDirectory(OMNI_CONFIG_DIR));
    }
    static bool missing(const char *path) {
        fs::DirectoryEntryType type;
        return fs::ResultPathNotFound::Includes(fs::GetEntryType(&type,path));
    }
    static bool move(const char *from,const char *to) { return R_SUCCEEDED(fs::RenameFile(from,to)); }
    static bool remove(const char *path) { return R_SUCCEEDED(fs::DeleteFile(path)); }
    static bool write(const char *path,omnirec::ini::View text) {
        if(R_FAILED(fs::CreateFile(path,text.size()))) return false;
        fs::FileHandle f;
        if(R_FAILED(fs::OpenFile(&f,path,fs::OpenMode_Write))) return false;
        const bool ok=R_SUCCEEDED(fs::WriteFile(f,0,text.data(),text.size(),fs::WriteOption::Flush));
        fs::CloseFile(f);
        return ok;
    }
    static size_t read(const char *path,void *buf,size_t cap) {
        fs::FileHandle f;
        if(R_FAILED(fs::OpenFile(&f,path,fs::OpenMode_Read))) return 0;
        size_t n=0;
        s64 size=0;
        const bool ok=R_SUCCEEDED(fs::GetFileSize(&size,f)) && size>0 && u64(size)<=cap &&
            R_SUCCEEDED(fs::ReadFile(&n,f,0,buf,size)) && n==u64(size);
        fs::CloseFile(f);
        return ok?n:0;
    }
};
constinit CaptureButton<RecordingFile> captureButton{};
bool saveSettings(const omnirec::Preferences& prefs) {
    return omnirec::ini::change<RecordingFile>(&prefs,nullptr);
}
bool logging=false;
void loadSettings() {
    omnirec::ini::Config config{};
    if(!omnirec::ini::load<RecordingFile>(config)) LogLine("config.ini: failed to load or initialize settings");
    logging=config.logging;
    LogSession(logging);
    settings=config.recording.config;
    useMp4=config.recording.mp4;
    recordedLayers=config.recording.layers;
    replayMode=config.recording.replay;
    gapStep=config.recording.gapStep;
    countAlpha=config.recording.countdownAlpha;
}
u64 duration() {
    return rec.sink.started ? armTicksToNs(armGetSystemTick()-rec.sink.started)/1000000000 : 0;
}
alignas(os::ThreadStackAlignment) constinit u8 stack[16_KB];
constinit os::ThreadType thread;

void stop(const char *why) {
    elapsed=duration();
    finalSeconds=static_cast<u32>(elapsed);
    // Publish the pending state before disabling recording. The indicator
    // can keep spinning during a slow SD flush without taking this mutex.
    finishStyle=(countAlpha.load()<<4)|(dotWanted?0u:0x80000000u);
    finishScene=5;
    stopUntil=UINT64_MAX;
    active=false;
    CloseMenuPlane();
    dotWanted=false;
    auto suppressed=Session::Suppressed;
    session.compare_exchange_strong(suppressed,Session::Cold);
    pending=false;
    deadline.start(0);
    ViewerLockSize(false);
    const bool ok=rec.close();
    const bool named=!ok || why || !rec.saved || rec.sink.finishNames(omnirec::naming(current.load()),rec.ended,rec.totalMediaMs);
    finishScene=omnirec::resultScene(ok,rec.saved,why!=nullptr);
    stopUntil=nowMs()+5400; // allows time for the OVL to yield and the helper to start
    rec.sink.status(!ok?"Save failed":why?why:!named?"Saved · Rename failed":rec.saved?"Saved":"No frames");
}
bool enough() {
    s64 bytes=0;
    available=R_SUCCEEDED(fs::GetFreeSpaceSize(&bytes,"sdmc:/")) && bytes>0 ? bytes : 0;
    return available>omnirec::Reserve;
}
bool processGone(u64 tid) {
    os::ProcessId pid{};
    return R_SUCCEEDED(g_pmdmnt_rc) && ::ams::pm::ResultProcessNotFound::Includes(
        ::ams::pm::dmnt::GetProcessId(&pid,ncm::ProgramId{tid}));
}

// Only the poll thread can commit an unload. No SM calls under the recorder
// mutex: an SM query can itself need to consult the recorder.
void pollUnload(u64 now) {
    static u64 nextCheck=0;
    static unsigned fenced=0;
    static bool haveFence=false;
    if(!drain::ready || !drain::closed || now<nextCheck) return;
    nextCheck=now+400;
    if(!drain::committed) {
        const unsigned token=drain::generation.load();
        if(!drain::closed || !drain::used) return;
        // SM holds its global lock from ShouldMitm through ConnectToPort.
        // HasMitm takes that same lock. Once it returns every positive reply
        // from before the gate closed has either queued a session or failed.
        if(!haveFence || fenced!=token) {
            SmUse guard;
            bool installed=false;
            if(!guard.ok() || R_FAILED(sm::mitm::HasMitm(&installed,drain::entries[0].name)) || !installed) {
                LogLine("unload: cannot confirm SM registration, retrying");
                nextCheck=now+3000;
                return;
            }
            fenced=token;
            haveFence=true;
        }
        unsigned total=0;
        // Check ports first (non-consuming). SF allocates its slot BEFORE
        // svcAcceptSession and retains it through subobject/clone creation.
        for(size_t j=0;j<drain::used;++j) {
            const auto &e=drain::entries[j];
            const Result rc=::svcWaitSynchronizationSingle(e.port,0);
            if(R_SUCCEEDED(rc)) ++total;
            else if(!svc::ResultTimedOut::Includes(rc)) {
                LogLine("unload: cannot inspect %.8s rc=0x%x",e.name.name,rc.GetValue());
                nextCheck=now+3000;
                return;
            }
        }
        unsigned counts[std::size(drain::entries)]{};
        for(size_t j=0;j<drain::used;++j) {
            const auto &e=drain::entries[j];
            if(e.count) total+=(counts[j]=e.count(e.manager));
        }
        // A resident controller owns HOME's HID connection, not a capture
        // service. Wait for its layer to close, but not for HOME to exit.
        const bool gone=!total && DonorIdle()
                         && ((drain::reconnectable && !dotLive) || processGone(0x420000000524543Bull))
                         && processGone(0x420000000524543Cull);
        {
            std::scoped_lock lk(mutex);
            if(token!=drain::generation || !drain::closed || background) return;
            if(drain::connections.exchange(total)!=total) {
                LogLine("unload: %u pending/live sessions",total);
                for(size_t j=0;j<drain::used;++j)
                    if(counts[j]) LogLine("unload: %.8s pool=%u",drain::entries[j].name.name,counts[j]);
            }
            if(!gone || active || pending || g_tx_net.load() || menuCommand.load()) return;
            drain::committed=true;
        }
    }
    // Never exit with a registered query endpoint. On a partial failure keep
    // serving negative queries, and retry only the remaining registrations.
    SmUse guard;
    if(!guard.ok()) return;
    for(size_t j=drain::used;j>0;--j) {
        auto &e=drain::entries[j-1];
        if(e.removed) continue;
        const auto rc=sm::mitm::UninstallMitm(e.name);
        if(R_FAILED(rc) && !sm::ResultNotRegistered::Includes(rc)) {
            LogLine("unload: %.8s rc=0x%x",e.name.name,rc.GetValue());
            nextCheck=now+3000;
            return;
        }
        e.removed=true;
    }
    for(const auto name : {sm::ServiceName::Encode("omrec:s"),sm::ServiceName::Encode("omrec")}) {
        const auto rc=sm::UnregisterService(name);
        if(R_FAILED(rc) && !sm::ResultNotRegistered::Includes(rc)) {
            LogLine("unload: %.8s rc=0x%x",name.name,rc.GetValue());
            nextCheck=now+3000;
            return;
        }
    }
    LogLine("unload: no sessions, services detached, exiting");
    LogWriteHeldNow();
    svc::ExitProcess();
}


void poll(void *) {
    static_cast<void>(fs::CreateDirectory(ROOT));
    {
        std::scoped_lock lk(mutex);
        loadLaunchMask();
        enough();
        rec.sink.status("Ready");
    }
    u64 checkAt=0,spaceAt=0,checkedMenu=0,mappingAt=0;
    for(;;) {
        os::SleepThread(TimeSpan::FromMilliSeconds(pending?20:100));
        const u64 now=nowMs();
        pollUnload(now);
        if(now>=mappingAt && background.load()) {
            mappingAt=now+2000;
            std::scoped_lock lk(mutex);
            if(background && captureButton.needsPoll()) {
                const bool wasActive=captureButton.active();
                if(!captureButton.set(wasActive,true) && wasActive) {
                    captureFailed=true;
                    LogLine("capture: remap lost, returning to system actions");
                }
            }
        }
        if(now>=checkAt || (pending && now>=deadline.until(now))) {
            checkAt=now+280;
            // Pick up edits made from Ultrahand itself once the menu closes.
            const auto hidden=menuUntil.load();
            if(hidden>checkedMenu && now>=hidden) {
                checkedMenu=hidden;
                loadLaunchMask();
            }
        }
        // A crashed display client must not leave hotkeys enabled indefinitely.
        // Check PM only after a missing heartbeat, never while saving or recording.
        const auto beat=lastControllerPoll.load();
        if(background && beat && now>beat+3000 && !active && !pending && !g_tx_net.load()) {
            if(processGone(0x420000000524543Bull) && beat==lastControllerPoll.load()) {
                if(!omnirec::setBackground(0)) dotLive=false;
            }
        }
        const auto command=menuCommand.exchange(0);
        const bool start=command==1, end=command==2;
        const bool toggle=keyRequest.exchange(false);
        if(end || (toggle && active)) {
            std::scoped_lock lk(mutex);
            if(active) stop(nullptr);
            continue;
        }
        if((start || toggle) && !pending && !active && !g_tx_net.load()) {
            // A shortcut may start the first recording after a language change.
            loadLaunchMask();
            std::scoped_lock lk(mutex);
            if(!background.load()) continue;
            if(!enough()) { rec.sink.status("SD error or low space"); continue; }
            auto suppressed=Session::Suppressed;
            session.compare_exchange_strong(suppressed,Session::Cold);
            stopUntil=0;
            menuSave=false;
            cancelledAt=0;
            deadline.start(nowMs()+omnirec::countdown(settings.load())*1000);
            const bool sound=!(settings.load()&8);
            if(sound) ++audioSession;
            pending=true;
            if(sound) WakeGameAudio();

            rec.sink.status("Preparing");
        }
        if(pending) {
            // Serialize the last countdown tick with cancellation. Both the
            // overlay and the HUD present this same absolute deadline.
            std::scoped_lock lk(mutex);
            if(!pending || !countdownReady(nowMs())) continue;
            os::GenerateRandomBytes(rec.recordingId,sizeof rec.recordingId);
            rec.partIndex=0;
            rec.saved=false;
            rec.totalMediaMs=0; rec.ended={};
            current=settings.load();
            rec.rate=omnirec::fps(current.load());
            rec.soundEnabled=!(current.load()&8);
            rec.mp4=useMp4.load();
            LogLine("overlays: recorded layers=0x%02x",unsigned(recordedLayers.load()));
            rec.sink.reset(omnirec::naming(current.load()),rec.mp4);
            ViewerLockSize(true);
            firstFrameMs=0;
            elapsed=0;
            rec.sink.status("Waiting for video");
            g_viewer_key_request=true;
            spaceAt=now+3000;
            active=true;
            pending=false;
            deadline.start(0);
        }
        if(now>=spaceAt) {
            std::scoped_lock lk(mutex);
            spaceAt=now+(active?3000:30000);
            if(!enough() && active) stop("SD error or low space");
            else if(active && rec.opened && !rec.sink.flush()) stop("Write failed");
            else if(active && rec.opened) {
                rec.checkGap(armTicksToNs(armGetSystemTick())/1000);
                if(rec.waiting) g_viewer_key_request=true;
            }
        }
    }
}
}
void LoadRecordingSettings() { loadSettings(); }
void StartNet() {
    if(!g_net_armed) return;
    if(R_FAILED(os::CreateThread(&thread,poll,nullptr,stack,sizeof stack,ThreadBasePriority()))) return;
    os::SetThreadNamePointer(&thread,"OmniRec.SD");
    os::StartThread(&thread);
    NoteThread(&thread);
}
bool NetClientPresent() { return active.load(); }
u64 GameAudioSession() {
    if(!pending.load() && !active.load()) return 0;
    return settings.load()&8 ? 0 : audioSession.load();
}
u32 NetIp() { return 0; }
bool NetSendBuffer(const void *data,size_t len) {
    std::scoped_lock lk(mutex);
    if(!active) return false;
    const bool wasWaiting=rec.waiting;
    if(!rec.receive(static_cast<const u8 *>(data),len,armTicksToNs(armGetSystemTick())/1000)) {
        stop("Stream or write error");
        return false;
    }
    if(rec.opened && !firstFrameMs.load()) {
        firstFrameMs=armTicksToNs(rec.sink.started)/1000000;
        dotWanted=!(current.load()&256);
    }
    if(!wasWaiting && rec.waiting) g_viewer_key_request=true;
    return true;
}
bool NetPostAsync(const void *data,size_t len) {
    sent=len;
    return NetSendBuffer(data,len);
}
bool NetWaitAsync(size_t *out) { if(out) *out=sent; return active.load(); }
void NetDropClient(const char *) {}
void NetLogStats(const char *) {}
u32 NetBusyPercent() { return 0; }
}

namespace omnirec {
using namespace ams::mitm::applet;
static bool backgroundBusy() {
    const auto now=nowMs();
    return active || pending || g_tx_net.load() ||
           (now<stopUntil.load() && (!menuSave || finishScene==5 || now<menuUntil.load()));
}
// Keep existing service sessions alive. Serialize the switch with recording start.
uint32_t setBackground(uint32_t enable) {
    std::scoped_lock lk(mutex);
    if(ams::drain::committed) return 2;
    if(enable && background.load()) return 0;
    if(backgroundBusy() || menuCommand.load()) return 1;
    // Session-only. The overlay owns the independent launcher boot flag.
    const bool block=enable && blockCapture(effective(settings.load(),launchMask.load(),reservedKeys.load()));
    // On boot the controllers can enumerate after the launcher starts.
    captureFailed=false;
    if(!captureButton.set(block,block)) {
        if(!enable) return 5;
        captureFailed=true;
        LogLine("capture: mapping failed, system actions unchanged");
    }
    if(enable) LogSession(logging);
    else LogEndSession();
    keyRequest=false;
    ams::drain::request(!enable);
    if(!enable) cancelledAt=0;
    background=enable!=0;
    rec.sink.status(enable?"Ready":"Module off");
    return 0;
}
// Our own OVL reports visibility over omrec. Routing its vi:m through the
// recorder would keep the display and binder sessions alive until menu exit.
static constinit std::atomic<u64> openingUntil{};
void openingMenu(bool opening) {
    openingUntil=opening?nowMs()+1500:0;
    if(opening) menuFrame();
}
bool openingDisplay() { return nowMs()<openingUntil.load(); }
uint64_t connectOverlay(uint64_t combos) {
    if(uint32_t(combos)) launchMask=uint32_t(combos);
    if(combos) reservedKeys=uint32_t(combos>>32); // zero is a read-only version probe
    uint64_t version=0;
    static_assert(sizeof(OMNI_VERSION)<=sizeof(version));
    std::memcpy(&version,OMNI_VERSION,sizeof(OMNI_VERSION));
    return version;
}
Info snapshot() {
    std::scoped_lock lk(mutex);
    Info i{};
    i.countdownAlpha=countAlpha.load();
    i.gapStep=gapStep.load();
    i.videoFlags=useMp4.load() | (recordedLayers.load()<<1);
    i.captureStatus=replayMode.load() | (captureFailed?4:0);
    i.connections=ams::drain::connections.load();
    i.enabled=background.load();
    i.busy=backgroundBusy();
    i.active=pending?2:active.load();
    if(i.active==1) std::memcpy(i.recordingId,rec.recordingId,sizeof i.recordingId);
    i.bytes=rec.sink.position();
    i.total=rec.sink.previousBytes+i.bytes;
    i.seconds=pending?0:active?duration():elapsed;
    i.freeBytes=available;
    i.config=omnirec::effective(settings.load(),launchMask.load(),reservedKeys.load());
    i.height=rec.opened?rec.height:0;
    i.fps10=rec.opened&&!rec.waiting?g_live_fps_x10.load():0;
    std::memcpy(i.status,rec.sink.message,sizeof i.status);
    return i;
}
uint32_t configure(uint64_t request) {
    const uint32_t raw=uint32_t(request);
    using namespace ams;
    std::scoped_lock lk(mutex);
    if(drain::committed) return 3;
    if(active || pending || g_tx_net.load()) return 1;
    if(request==ini::LogOn || request==ini::LogOff) {
        const bool on=request==ini::LogOn;
        if(on && background.load() && !LogEnable(true)) return 3;
        if(!ini::change<RecordingFile>(nullptr,nullptr,&on)) {
            if(!logging) LogEnable(false);
            return 3;
        }
        logging=on;
        if(!on) LogEnable(false);
        return 0;
    }
    Preferences prefs{raw,countAlpha.load(),useMp4.load(),replayMode.load(),gapStep.load(),recordedLayers.load()};
    if(!applyUpdate(prefs,request)) return 2;
    if(effective(raw,launchMask.load(),reservedKeys.load())!=raw) return 4;
    const bool previous=captureButton.active();
    if(!captureButton.set(background.load() && blockCapture(raw))) {
        captureFailed=true;
        return 5;
    }
    if(!saveSettings(prefs)) {
        if(!captureButton.set(previous)) {captureFailed=true;return 5;}
        return 3;
    }
    captureFailed=false;
    replayMode=prefs.replay;
    gapStep=prefs.gapStep;
    countAlpha=prefs.countdownAlpha;
    useMp4=prefs.mp4;
    recordedLayers=prefs.layers;
    ams::mitm::applet::settings=raw;
    return 0;
}
uint32_t liveSettings() { return current.load(); }
static uint32_t cancelPacket(uint64_t now) {
    const auto snapshot=cancelledAt.load();
    if(!snapshot) return 0;
    const auto start=snapshot>>13;
    const auto age=now>start?now-start:0;
    // Scene 10: 10 bits of remaining time and 8 bits of age in 5 ms
    // units, separated by 3 bits for the original countdown in seconds.
    // Extend the fully visible label by 625 ms without slowing either
    // transition or changing the 8-bit timeline used by a resident HUD.
    constexpr uint64_t hold=625,still=700;
    if(age>=1250+hold) return 0;
    const auto frame=age<=still?age:age<still+hold?still:age-hold;
    return 10u|(countAlpha.load()<<4)|(uint32_t(snapshot&8191)<<11)|(uint32_t(frame/5)<<24);
}
static uint32_t scenePacket(uint64_t now) {
    if(const auto cancel=cancelPacket(now)) return cancel;
    // Bits 0..3 hold the scene, 4..10 the transparency percentage. For save cards bit 31
    // skips the return flight when there was no recording capsule.
    const auto end=stopUntil.load();
    if(end>now) return finishScene.load()|finishStyle.load()|((finalSeconds.load()&0xfffff)<<11);
    const bool live=dotWanted.load();
    if(active && !live && !(current.load()&256))
        return 4|(omnirec::transparency(current.load())<<4);
    const auto until=deadline.until(now);
    const auto state=visual(now,until,live,false);
    if(state==4 && (settings.load()&256)) return 0;
    if(state>=11 && state<=15) {
        // Progress is tied to the recording deadline, not to the helper's startup time.
        return state|(countAlpha.load()<<4)|(static_cast<u32>(until-now)<<11)|(omnirec::countdown(settings.load())<<24);
    }
    if(state==1) {
        const auto start=firstFrameMs.load();
        return state|(omnirec::transparency(current.load())<<4)|(static_cast<u32>(now>start?(now-start)/1000:0)<<11);
    }

    return state?state|(countAlpha.load()<<4):0;
}
uint32_t dotState() {
    dotLive=true;
    const auto now=nowMs();
    if(menuVisible(now) || session==Session::Suppressed) return 0;
    const auto packet=scenePacket(now);
    const auto scene=packet&15;
    if(menuSave && scene>=5 && scene<=8) return 0;
    return packet;
}
// No recorder mutex here: the UI can animate during a blocking SD flush.
bool recordsLayer(VideoLayer layer) { return recordedLayers.load() & layerBit(layer); }
// Independent of the display HUD and its VI sessions. Zero means hidden.
uint32_t videoBadge() {
    if(!recordsLayer(VideoLayer::Badge) || !active.load()) return 0;
    const auto start=firstFrameMs.load(),now=nowMs();
    const auto raw=current.load();
    if(!start || now<start || transparency(raw)>=100) return 0;
    return 0x80000000u | (position(raw)<<26) | (transparency(raw)<<19) |
           uint32_t(((now-start)/1000)%360000);
}
bool wantsMenuFrame() { return active.load() && recordsLayer(VideoLayer::Menu); }
uint32_t menuPacket() {
    const auto now=nowMs();
    const bool watching=menuWatching.load() && menuVisible(now);
    reserveMenu(now+350);
    const auto packet=scenePacket(now);
    const auto scene=packet&15;
    if(scene<5 || scene>8) {
        menuWatching=true;
        // Bit 31 is available only in live/hidden/waiting menu packets.
        if((scene==0 || scene==1 || scene==4) && wantsMenuFrame()) return packet|0x80000000u;
        return packet;
    }
    // Only the menu that was already on screen can take over a shortcut save.
    // Bit 31 is the one-shot handoff here; the HUD keeps its flight flag.
    menuWatching=false;
    const bool handoff=watching && !menuSave.exchange(true);
    return (packet&0x7fffffffu)|(handoff?0x80000000u:0u);
}
uint64_t hudPacket() {
    lastControllerPoll=nowMs();
    const auto packet=dotState();
    // Freeze the slot for the entire recording including its return flight.
    const auto raw=pending.load()?settings.load():current.load();
    return packet ? packet|(uint64_t(omnirec::position(raw))<<32)|(uint64_t(countAlpha.load())<<40)|(uint64_t(omnirec::transparency(raw))<<48)|(uint64_t(hudLanguage.load())<<56) : 0;
}
enum class Gesture { Press, Release, Complete };
static void countdownGesture(CountdownClock::Input source,Gesture event) {
    if(!pending.load()) return;
    std::scoped_lock lk(mutex);
    if(!pending || active) return;
    const auto now=nowMs();
    if(event==Gesture::Press) { deadline.press(source,now); return; }
    if(event==Gesture::Release) { deadline.release(source,now); return; }
    // Only a gesture that began on this countdown may cancel it.
    if(!deadline.held(source) || deadline.until(now)<=now) return;
    const auto left=deadline.until(now)-now;
    cancelledAt=(now<<13)|(uint64_t(countdown(settings.load()))<<10)|((left+4)/5);
    deadline.start(0);
    pending=false;
    rec.sink.status("Ready");
}
void menuAction(uint32_t command) {
    if(command==3) {
        countdownGesture(CountdownClock::Menu,Gesture::Release);
        auto suppressed=Session::Suppressed;
        session.compare_exchange_strong(suppressed,Session::Cold);
        menuWatching=false;
        menuUntil=0;
        return;
    }
    if(!background.load()) return;
    // A late cancel must never turn into a stop/save on the first frame.
    if(command>=4 && command<=6) {
        countdownGesture(CountdownClock::Menu,command==4?Gesture::Complete:
                         command==5?Gesture::Press:Gesture::Release);
        return;
    }
    if(pending.load()) return;
    if((command==1 && !active) || (command==2 && active)) {
        if(command==2) menuSave=true;
        reserveMenu(nowMs()+350);
        menuCommand=command;
    }
}
uint32_t controllerState() {
    lastControllerPoll=nowMs();
    if(!background.load()) return 0;
    const auto now=nowMs();
    if(menuVisible(now) || session==Session::Suppressed) return 1;
    const auto raw=current.load();
    const bool waiting=active && !(raw&256) && omnirec::countdown(raw)>0;
    return (cancelPacket(now) || deadline.until(now)>now || (stopUntil.load()>now && !menuSave) ||
            waiting || dotWanted.load()) ? 2 : 1;
}
void saveShown() {
    if(finishScene.load()>=6 && !active && !pending) stopUntil=0;
}
void dotClosed() {
    dotLive=false;
}
void menuFrame() {
    // Called before forwarding the overlay's first buffer. Never take the
    // recording mutex on VI's dispatch thread. Bound the wait on a dead helper.
    const u64 now=nowMs();
    session=Session::Tracked;
    reserveMenu(now+450);
    if(dotLive) {
        for(unsigned n=0; n<40 && dotLive; ++n)
            ams::os::SleepThread(ams::TimeSpan::FromMilliSeconds(1));
        if(dotLive) dotLive=false;
    }
}
bool indicatorRunning() { return dotLive.load() || pending.load(); }
bool menuKeys(uint32_t held) {
    static bool prev=false;
    const auto mask=launchMask.load();
    const bool down=mask && (held&mask)==mask;
    if(down && !prev) {
        reserveMenu(nowMs()+1000);
        auto old=session.load();
        if((active || pending) && old!=Session::Tracked)
            session.compare_exchange_strong(old,old==Session::Cold?Session::Suppressed:Session::Cold);
    }
    prev=down;
    return down;
}
uint32_t captureMapping(uint64_t pad,bool& cached) {
    if(!background.load()) return MappingInactive;
    return captureButton.mappingResult(HidsysUniquePadId{pad},&cached);
}
bool captureHeld(bool shared,bool allowTap,bool& fast) {
    return captureButton.read(shared,allowTap,nowMs(),fast,replayMode.load(),omnirec::gapMs(gapStep.load()));
}
uint32_t shortcutConfig() {
    if(!background.load()) return 0;
    return effective(settings.load(),launchMask.load(),reservedKeys.load());
}
void shortcutInput(bool down,bool completed) {
    // Called on the HID thread at press, completion and release. Keep the
    // original intent even if recording starts before the 500 ms threshold.
    static bool cancelling=false;
    if(!down) {
        if(cancelling) countdownGesture(CountdownClock::Shortcut,Gesture::Release);
        cancelling=false;
    } else if(!completed) {
        cancelling=pending.load();
        if(cancelling) countdownGesture(CountdownClock::Shortcut,Gesture::Press);
    } else if(cancelling) {
        countdownGesture(CountdownClock::Shortcut,Gesture::Complete);
        cancelling=false;
    } else if(background.load() && !pending.load()) keyRequest=true;
}
}

namespace ams::mitm::applet {
    bool IsOmniMenuOpening() { return ::omnirec::openingDisplay(); }
}
