#include "capture_debug.hpp"
// OmniRec, GPL-2.0. Local recording output.
// No listener, beacon or socket. One producer, bounded asynchronous SD output.
#include "recording_output.hpp"
#include "audio.hpp"
#include "overlay_capture.hpp"
#include "logger.hpp"
#include "video_capture.hpp"
#include "control.h"
#include "omni_ini.hpp"
#include "feedback_events.hpp"
#include "feedback_hid.hpp"
#include "timestamps.hpp"
#include "hooks.hpp"
#include "menu.hpp"
#include "countdown.hpp"
#include "arm_file.hpp"
#include "service_manager.hpp"
#include "omni_version.h"
#include "capture_button.hpp"
#include "hud_language.h"
#include "launcher_protocol.h"
#include "drain.hpp"
#include "memory_donor.hpp"
#include <algorithm>
#include <cstdio>
#include <cinttypes>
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
    omnirec::names::Stem prefix{},finalStem{};
    unsigned rule{},copy{};
    u64 started{}, previousBytes{};
    bool mp4=false;
    os::EventType queued{},completed{};
    bool async=false;
    // 45 additional 192 KiB slots can be borrowed from the idle VIC
    // copy surface. The packet buffer remains outside both ranges.
    static constexpr size_t MaxDepth=67;
    size_t depth=0,peakDepth=0;
    struct Job { s64 at; size_t bytes; bool sync; u64 queuedAt; } jobs[MaxDepth]{};
    // Producer-side hint only. The acquisition hook must never wait for space.
    std::atomic<unsigned> publishedDepth{};
    bool syncNext=false;
    u64 deferredSync=0;
    bool room() const {
        // A maximum-sized encoded packet, two audio batches, container
        // overhead and a partially occupied head fit within 14 slots.
        const auto slots=publishedDepth.load();
        return slots>=14 && backlog()<=slots-14;
    }
    u64 startWaitUs=0,startWaits=0,startPeak=0;
    u64 copyUs=0,ioUs=0,flushUs=0,growUs=0,maxQueueUs=0,maxGrowUs=0;
    u64 firstIoUs=0,firstGrowUs=0,firstJobs=0,grows=0,growFailures=0;
    s64 allocated=0;
    bool reserve=true;
    u64 skippedGrowth=0;
    unsigned growthCooldown=0;
    bool startup(u64 tick) const {
        return started && armTicksToNs(tick-started)<9000000000ull;
    }
    u8 *ring=nullptr;
    std::atomic<u64> produced{},consumed{},writeNs{};
    std::atomic<bool> failed{};
    u64 peak=0,waits=0,blockedUs=0,sampleAt=0,priorNs=0;
    bool usedRing=false;
    u64 writes=0,maxWriteUs=0,maxWaitUs=0,slowWrites=0;
    void reset(unsigned preset,bool useMp4) {
        mp4=useMp4;
        failed=false;
        peak=waits=blockedUs=priorNs=0;
        usedRing=false;
        peakDepth=depth; syncNext=false; deferredSync=0;
        startWaitUs=startWaits=startPeak=0;
        copyUs=ioUs=flushUs=growUs=maxQueueUs=maxGrowUs=0;
        firstIoUs=firstGrowUs=firstJobs=grows=growFailures=0;
        writeNs=0;
        sampleAt=armGetSystemTick();
        writes=maxWriteUs=maxWaitUs=slowWrites=0;
        rule=omnirec::names::style(preset)|(preset&omnirec::names::NoPrefix); copy=serial=0; numbered=false; prefix[0]=finalStem[0]=0;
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
        if(R_FAILED(fs::OpenFile(&file,path,fs::OpenMode_Write|fs::OpenMode_AllowAppend|(mp4?fs::OpenMode_Read:0)))) {
            // Only this newly created, still-empty file belongs to this attempt.
            static_cast<void>(fs::DeleteFile(path));
            return false;
        }
        allocated=0;
        if(serial==1) skippedGrowth=0;
        growthCooldown=0;
        reserve=true;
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
            if(!renamePart(from,index,to,index)) return false;
            if(!index || index==serial) std::snprintf(finalStem,sizeof finalStem,"%s",to);
            return true;
        };
        return finalize(prefix,serial,preset,digits,[this](const char *b,unsigned i){return exists(b,i);},move);
    }
    uint64_t position() const { return offset+fill; }
    // Producer owns fill/offset. Release-publish complete slots to the SD
    // thread. It stages each write in ordinary memory for filesystem IPC.
    void writeJob(const Job &job,size_t slots,u64 tick) {
        if(failed.load()) return;
        const bool early=startup(tick);
        maxQueueUs=std::max<u64>(maxQueueUs,armTicksToNs(tick-job.queuedAt)/1000);
        const u64 copied=armGetSystemTick();
        copyUs+=armTicksToNs(copied-tick)/1000;
        // Extend only on the writer, never on the first-frame capture path.
        // On a nearly full card ordinary append may still fit.
        const s64 end=job.at+static_cast<s64>(job.bytes);
        const bool needsGrowth=slots && reserve && job.bytes==sizeof(buffer) && end>allocated;
        // Drain queued video before spending I/O time reserving more space.
        // A slow reservation backs off for 32 writes, not the entire file.
        const u64 pressure=slots?backlog():0;
        const bool defer=pressure>4 || growthCooldown;
        if(growthCooldown) --growthCooldown;
        if(needsGrowth && defer) ++skippedGrowth;
        if(needsGrowth && !defer) {
            constexpr s64 block=2*1024*1024;
            const s64 step=(slots>22 && grows && maxGrowUs<25000)?2*block:block;
            const s64 target=((end+step-1)/step)*step;
            if(R_SUCCEEDED(fs::SetFileSize(file,target))) {
                allocated=target;
                ++grows;
            } else {
                reserve=false;
                ++growFailures;
            }
            const u64 cost=armTicksToNs(armGetSystemTick()-copied)/1000;
            growUs+=cost;
            maxGrowUs=std::max(maxGrowUs,cost);
            if(early) firstGrowUs+=cost;
            // Avoid repeated slow reservations on filesystems that zero-fill.
            if(cost>=50000) growthCooldown=32;
        }
        const u64 before=armGetSystemTick();
        bool ok=!job.bytes || R_SUCCEEDED(fs::WriteFile(file,job.at,buffer,job.bytes,fs::WriteOption::None));
        const u64 written=armGetSystemTick();
        const u64 io=armTicksToNs(written-before)/1000;
        ioUs+=io;
        if(early) { firstIoUs+=io; ++firstJobs; }
        if(ok && job.sync) {
            ok=R_SUCCEEDED(fs::FlushFile(file));
            flushUs+=armTicksToNs(armGetSystemTick()-written)/1000;
        }
        if(!ok) failed=true;
        const u64 ns=armTicksToNs(armGetSystemTick()-tick);
        writeNs+=ns;
        ++writes;
        maxWriteUs=std::max<u64>(maxWriteUs,ns/1000);
        if(ns>=50000000) ++slowWrites;
    }
    os::SdkMutex slotLock{};
    size_t bias=0;
    size_t slot(u64 seq) const { return (seq%depth+bias)%depth; }
    void consume() {
        u64 tail=consumed.load(std::memory_order_relaxed);
        while(tail!=produced.load(std::memory_order_acquire)) {
            Job job;
            size_t slots;
            const auto tick=armGetSystemTick();
            {
                std::scoped_lock guard(slotLock);
                const auto i=slot(tail);
                job=jobs[i];
                slots=depth;
                if(job.bytes) std::memcpy(buffer,ring+i*sizeof(buffer),job.bytes);
            }
            // The in-flight job owns a private copy across a ring resize.
            writeJob(job,slots,tick);
            consumed.store(++tail,std::memory_order_release);
            os::SignalEvent(&completed);
        }
    }
    static void writer(void *p) {
        auto &s=*static_cast<Storage*>(p);
        for(;;) {
            os::WaitEvent(&s.queued);
            s.consume();
        }
    }
    u64 backlog() const { return produced.load()-consumed.load(); }
    unsigned utilization() {
        const auto now=armGetSystemTick(), total=writeNs.load();
        const auto elapsed=armTicksToNs(now-sampleAt);
        const auto percent=elapsed?std::min<u64>(100,(total-priorNs)*100/elapsed):0;
        sampleAt=now; priorNs=total;
        return unsigned(percent);
    }
    bool waitBelow(u64 limit) {
        if(backlog()>=limit) {
            const u64 tick=armGetSystemTick();
            do { os::WaitEvent(&completed); } while(backlog()>=limit);
            if(limit==depth && depth) {
                const auto us=armTicksToNs(armGetSystemTick()-tick)/1000;
                ++waits; blockedUs+=us;
                if(startup(tick)) { ++startWaits; startWaitUs+=us; }
                maxWaitUs=std::max<u64>(maxWaitUs,us);
            }
        }
        return !failed.load();
    }
    bool submit(bool syncCard) {
        if(failed.load()) return false;
        if(!fill && !syncCard) return true;
        const Job job{offset,fill,syncCard || syncNext,armGetSystemTick()};
        syncNext=false;
        if(ring) {
            if(!waitBelow(depth)) return false;
            const auto head=produced.load();
            jobs[slot(head)]=job;
            const auto count=backlog()+1;
            peak=std::max<u64>(peak,count);
            if(startup(job.queuedAt)) startPeak=std::max(startPeak,count);
            produced.store(head+1,std::memory_order_release);
            os::SignalEvent(&queued);
        } else writeJob(job,0,armGetSystemTick());
        offset+=fill; fill=0;
        if(job.bytes && serial==2 && !job.at && waitBelow(1))
            numbered=renamePart(prefix,0,prefix,1);
        return !failed.load();
    }
    bool drain(bool syncCard=false) {
        // Even on failure, fence every published slot before closing/unmapping.
        const bool ok=submit(syncCard);
        return waitBelow(1) && ok;
    }
    // Caller serializes appends. With no published jobs, only the partial
    // head belongs to the old ring. Preserve it when the modulo changes.
    bool expand(u8 *base,size_t bytes) {
        const auto target=std::min(MaxDepth,bytes/sizeof(buffer));
        if(!base || !ring || failed.load() || target<=depth || backlog()) return false;
        const auto head=produced.load();
        if(fill) std::memmove(base+(head%target)*sizeof(buffer),ring+slot(head)*sizeof(buffer),fill);
        ring=base;
        bias=0; depth=target;
        peakDepth=std::max(peakDepth,depth);
        publishedDepth=depth;
        return true;
    }
    bool changeRing(u8 *base,size_t bytes) {
        publishedDepth=0;
        // Wait only until the permanent suffix can hold the outstanding
        // jobs and partial head. Never move the writer's current payload.
        const size_t keep=bytes/sizeof(buffer);
        if(ring && base && keep==22 && depth==MaxDepth &&
           base==ring+(MaxDepth-22)*sizeof(buffer) && !bias &&
           waitBelow(keep+1-(fill!=0))) {
            std::scoped_lock guard(slotLock);
            const auto tail=consumed.load(), head=produced.load();
            const size_t first=depth-keep;
            // Align the retained suffix in place, even across a wrap. A
            // window of <=keep entries can intersect the suffix only once.
            const size_t start=(tail%depth+keep-first%keep)%keep;
            bias=(start+keep-tail%keep)%keep;
            for(auto seq=tail;seq<head+(fill!=0);++seq) {
                const size_t src=seq%depth, dst=(seq%keep+bias)%keep;
                if(src>=first) continue;
                const size_t len=seq==head?fill:jobs[src].bytes;
                std::memcpy(base+dst*sizeof(buffer),ring+src*sizeof(buffer),len);
            }
            // Metadata overlaps its old indices. Stage the descriptors first.
            Job saved[22];
            for(auto seq=tail;seq<head;++seq) saved[seq-tail]=jobs[seq%depth];
            for(auto seq=tail;seq<head;++seq) jobs[(seq%keep+bias)%keep]=saved[seq-tail];
            ring=base;
            depth=keep;
            publishedDepth=depth;
            return !failed.load();
        }
        if(!drain()) { ring=nullptr; depth=0; publishedDepth=0; return false; }
        bias=0;
        depth=async && base && bytes>=11*sizeof(buffer)?std::min(MaxDepth,bytes/sizeof(buffer)):0;
        ring=depth?base:nullptr;
        publishedDepth=depth;
        peakDepth=std::max(peakDepth,depth);
        if(ring) usedRing=true;
        return true;
    }
    bool append(const void *ptr,size_t n) {
        auto p=static_cast<const u8 *>(ptr);
        while(n) {
            if(ring && !fill && !waitBelow(depth)) return false;
            auto *dst=ring?ring+slot(produced.load())*sizeof(buffer):buffer;
            const size_t chunk=std::min(n,sizeof(buffer)-fill);
            std::memcpy(dst+fill,p,chunk);
            fill+=chunk; p+=chunk; n-=chunk;
            if(fill==sizeof(buffer) && !submit(false)) return false;
        }
        return true;
    }
    bool syncRoom() const { return !ring || backlog()<std::min<size_t>(depth/2,10); }
    bool periodicSync() {
        if(failed.load()) return false;
        // Never wait for a queue slot while holding the control lock.
        if(!syncRoom()) {
            syncNext=true;
            ++deferredSync;
            return true;
        }
        return submit(true);
    }
    bool flush() { return drain(true); }
    // Drain once before reusing buffer for MP4 index assembly. No new
    // jobs can be published until the recorder has closed this part.
    bool beginIndex(uint64_t end) {
        if(!mp4 || !drain() || end<position() || end>UINT32_MAX) return false;
        if(R_FAILED(fs::SetFileSize(file,end))) return false;
        allocated=offset=static_cast<s64>(end);
        return true;
    }
    bool indexRead(uint64_t at,u8 *dst,size_t n) {
        size_t got=0;
        return at+n<=position() && R_SUCCEEDED(fs::ReadFile(&got,file,at,dst,n)) && got==n;
    }
    bool indexWrite(uint64_t at,const u8 *src,size_t n) {
        return at+n<=position() && R_SUCCEEDED(fs::WriteFile(file,at,src,n,fs::WriteOption::None));
    }
    bool patchEnd(uint64_t at,const unsigned char* data,size_t n) {
        return drain() && R_SUCCEEDED(fs::WriteFile(file,at,data,n,fs::WriteOption::None));
    }
    bool close() {
        bool ok=drain();
        // Drop unused preallocation after every part, before the final flush.
        if(allocated>offset && R_FAILED(fs::SetFileSize(file,offset))) ok=false;
        const u64 tick=armGetSystemTick();
        if(R_FAILED(fs::FlushFile(file))) ok=false;
        flushUs+=armTicksToNs(armGetSystemTick()-tick)/1000;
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
// Single-consumer, in-process events. The producer and control loop must
// never consume each other's notifications. The atomics own all state.
constinit os::EventType commandWake{},resumeWake{};
constinit std::atomic<bool> background{false};
constinit std::atomic<u32> menuCommand{0};
// The stop source owns the result, even if its display closes during I/O.
constinit std::atomic<bool> menuSave{false},menuWatching{false};
constinit std::atomic<u64> lastControllerPoll{0};
constinit std::atomic<u32> hudLanguage{0};
constinit std::atomic<bool> active{false};
// active owns the file (including while paused). suspended gates capture only.
// Keep the clock frozen until the new stream has delivered an actual IDR.
constinit std::atomic<bool> suspended{false};
constinit std::atomic<u64> frozenMs{0};
constinit std::atomic<u64> shortcutBits{omnirec::shortcut::Set{}.pack()};
constinit std::atomic<bool> resumeQueued{false};
constinit size_t sent=0;
constinit std::atomic<u8> gapStep{omnirec::DefaultGapStep};
constinit bool captureFailed=false;
constinit std::atomic<bool> useMp4{false};
constinit uint16_t timerSeconds=0; // settings mutex
constinit std::atomic<u8> recordedLayers{omnirec::DefaultLayers};
constinit std::atomic<u32> countAlpha{omnirec::DefaultCountdownAlpha};
constinit std::atomic<u32> settings{omnirec::Default},current{omnirec::Default};
// Both command slots keep the triggering controller in bits 8..15 until
// the recorder accepts that command. Rejected inputs never steal feedback.
constinit std::atomic<u32> keyRequest{0};
constinit std::atomic<bool> dotWanted{false},dotLive{false},pending{false};
constinit std::atomic<u64> firstFrameMs{0},stopUntil{0};
constinit std::atomic<u32> finalSeconds{0},finishScene{0},finishStyle{0};
constinit std::atomic<bool> finishPaused{false};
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
    static bool setBoot(bool enabled) {
        fs::DirectoryEntryType type;
        const auto result=fs::GetEntryType(&type,LAUNCH_FLAG);
        if(R_SUCCEEDED(result))
            return type==fs::DirectoryEntryType_File && (enabled || remove(LAUNCH_FLAG));
        if(!fs::ResultPathNotFound::Includes(result)) return false;
        if(!enabled) return true;
        static_cast<void>(fs::CreateDirectory(LAUNCH_DIR));
        return R_SUCCEEDED(fs::CreateFile(LAUNCH_FLAG,0));
    }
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
    ::omnirec::feedback::mode=config.feedbackMode;
    ::omnirec::feedback::profile=::omnirec::feedback::effective(config.feedbackMode,config.controller);
    ::omnirec::feedback::refreshRouting();
    logging=config.logging;
    LogSession(logging);
    settings=config.recording.config;
    useMp4=config.recording.mp4;
    timerSeconds=config.recording.stopSeconds;
    recordedLayers=config.recording.layers;
    shortcutBits=config.recording.bindings.pack();
    gapStep=config.recording.gapStep;
    countAlpha=config.recording.countdownAlpha;
}
u64 duration() {
    if(const auto cut=frozenMs.load()) return cut/1000;
    const auto start=firstFrameMs.load(),now=nowMs();
    return start && now>start ? (now-start)/1000 : 0;
}
bool limitReached(unsigned seconds,u64 now) {
    // frozenMs also covers the gap between Resume and the first new IDR.
    return seconds && active && !frozenMs && omnirec::timer::due(firstFrameMs.load(),now,seconds);
}
alignas(os::ThreadStackAlignment) constinit u8 stack[16_KB];
constinit os::ThreadType thread,writerThread;
alignas(os::ThreadStackAlignment) constinit u8 writerStack[8_KB];

void stop(const char *why) {
    elapsed=duration();
    finalSeconds=static_cast<u32>(elapsed);
    // Publish the pending state before disabling recording. The indicator
    // can keep spinning during a slow SD flush without taking this mutex.
    // The capture clock remains frozen until the first resumed IDR.
    finishPaused=frozenMs.load()!=0;
    finishStyle=(countAlpha.load()<<4)|(dotWanted?0u:0x80000000u);
    ::omnirec::feedback::notify();
    finishScene=5;
    stopUntil=UINT64_MAX;
    active=false;
    suspended=false;
    resumeQueued=false;
    frozenMs=0;
    CloseMenuPlane();
    dotWanted=false;
    auto suppressed=Session::Suppressed;
    session.compare_exchange_strong(suppressed,Session::Cold);
    pending=false;
    deadline.start(0);
    ViewerLockSize(false);
    const u64 savingAt=nowMs();
    const bool ok=rec.close();
    const bool named=!ok || why || !rec.saved || rec.sink.finishNames(omnirec::naming(current.load()),rec.ended,rec.totalMediaMs);
    if(logging) {
        const auto saveTime=nowMs()-savingAt;
        Storage::Path path{};
        if(ok && named && rec.saved && !why)
            rec.sink.filePath(path,rec.sink.finalStem[0]?rec.sink.finalStem:rec.sink.prefix,rec.partIndex>1?1:0);
        const auto &io=rec.sink;
        LogLine("storage: async=%u jobs=%llu slow_50ms=%llu max_write_us=%llu max_wait_us=%llu",
                unsigned(io.usedRing),(unsigned long long)io.writes,(unsigned long long)io.slowWrites,
                (unsigned long long)io.maxWriteUs,(unsigned long long)io.maxWaitUs);
        LogLine("storage: slots=%u peak=%llu full_waits=%llu blocked_ms=%llu write_ms=%llu",
                unsigned(io.usedRing?io.peakDepth:0),(unsigned long long)io.peak,(unsigned long long)io.waits,
                (unsigned long long)(io.blockedUs/1000),(unsigned long long)(io.writeNs.load()/1000000));
        LogLine("storage: first9s jobs=%llu peak=%llu full_waits=%llu blocked_ms=%llu io_ms=%llu grow_ms=%llu",
                (unsigned long long)io.firstJobs,(unsigned long long)io.startPeak,(unsigned long long)io.startWaits,
                (unsigned long long)(io.startWaitUs/1000),(unsigned long long)(io.firstIoUs/1000),(unsigned long long)(io.firstGrowUs/1000));
        LogLine("storage: copy_ms=%llu io_ms=%llu flush_ms=%llu grows=%llu failures=%llu grow_ms=%llu max_grow_us=%llu max_queue_us=%llu deferred_sync=%llu growth_skips=%llu",
                (unsigned long long)(io.copyUs/1000),(unsigned long long)(io.ioUs/1000),(unsigned long long)(io.flushUs/1000),
                (unsigned long long)io.grows,(unsigned long long)io.growFailures,(unsigned long long)(io.growUs/1000),
                (unsigned long long)io.maxGrowUs,(unsigned long long)io.maxQueueUs,(unsigned long long)io.deferredSync,(unsigned long long)io.skippedGrowth);
        const auto &m=rec.metrics;
        LogLine("record: result=%s parts=%u bytes=%" PRIu64 " duration_ms=%" PRIu64 " save_ms=%" PRIu64 " first_file=%s",
            !ok?"close-failed":why?why:!named?"rename-failed":rec.saved?"saved":"no-frames",
            rec.partIndex,rec.sink.previousBytes+rec.sink.position(),rec.totalMediaMs,saveTime,path[0]?path:"-");
        const auto &debug=::omnirec::captureDebug;
        LogLine("kdebug: direct=%u peak=%u aux_attaches=%u main_fail=%u aux_fail=%u last_rc=0x%x tesla_reuse=%u",
                debug.live.load(),debug.peak.load(),debug.samples.load(),debug.mainFailures.load(),
                debug.auxFailures.load(),debug.lastError.load(),debug.reused.load());
        LogLine("record: frames=%" PRIu64 " gaps_250ms=%" PRIu64 " max_gap_ms=%" PRIu64,m.frames,m.gapCount,m.maxGapUs/1000);
        if(rec.soundEnabled && rec.saved && ok)
            LogLine("record: pcm_ms=%" PRIu64 " silence_added_ms=%" PRIu64 " overlap_removed_ms=%" PRIu64 " audio_minus_video_ms=%" PRId64,
                    m.audioFrames/48,m.padded/48,m.trimmed/48,m.endDeltaMs());
        if(rec.soundEnabled && rec.saved && ok) {
            constexpr const char* names[]={"HOME","Album","game","transition"};
            for(unsigned i=0;i<nxrec::Recorder::Metrics::Count;++i)
                if(m.received[i] || m.padding[i])
                    LogLine("audio: source=%s input_ms=%" PRIu64 " silence_added_ms=%" PRIu64
                            " zero_pcm_ms=%" PRIu64 " longest_zero_ms=%" PRIu64,
                            names[i],m.received[i]/48,m.padding[i]/48,m.zeroFrames[i]/48,m.longestZero[i]/48);
        }
    }
    ::omnirec::feedback::notify(ok && named && rec.saved && !why ? ::omnirec::feedback::Saved : ::omnirec::feedback::Failed);
    finishScene=omnirec::resultScene(ok,rec.saved,why!=nullptr);
    stopUntil=nowMs()+5400; // allows time for the OVL to yield and the helper to start
    rec.sink.status(!ok?"Save failed":why?why:!named?"Saved · Rename failed":rec.saved?"Saved":"No frames");
}
// Called by the existing poll thread under the recorder lock. Don't wait
// here for the producer: detaching its borrowed SD staging ring needs it too.
void pauseControl(unsigned command,unsigned source) {
    if(!active || !rec.opened) return;
    if(command==omnirec::PauseRecording && !suspended) {
        ::omnirec::feedback::owner.store(source);
        // The previous resume may have found the producer already running.
        os::ClearEvent(&resumeWake);
        suspended=true;
        CloseMenuPlane();
        resumeQueued=false;
        if(!rec.suspend() || !rec.checkpoint() || !rec.sink.periodicSync()) { stop("Write failed"); return; }
        frozenMs=rec.mediaMs();
        ::omnirec::feedback::notify(::omnirec::feedback::Pause);
        rec.sink.status("Paused");
        if(logging) LogLine("record: paused at_ms=%" PRIu64 " frames=%" PRIu64,rec.mediaMs(),rec.metrics.frames);
    }
    if(command==omnirec::ResumeRecording && suspended && !resumeQueued) {
        ::omnirec::feedback::owner.store(source);
        // Silence the paused state now. Only the first accepted IDR confirms resume.
        ::omnirec::feedback::notify();
        resumeQueued=true;
    }
    // g_tx_net is cleared after the final NVENC fence, audio detach and
    // stage drain. A quick resume must never accept the old stream's payload.
    if(resumeQueued && !g_tx_net.load()) {
        resumeQueued=false;
        rec.pending={};
        if(rec.soundEnabled) ++audioSession;
        g_viewer_key_request=true;
        rec.sink.status("Waiting for keyframe");
        suspended=false;
        if(rec.soundEnabled) WakeGameAudio();
        os::SignalEvent(&resumeWake);
    }
}
u64 cardFreeBytes() {
    s64 bytes=0;
    return R_SUCCEEDED(fs::GetFreeSpaceSize(&bytes,"sdmc:/")) && bytes>0 ? bytes : 0;
}
bool enough() {
    available=cardFreeBytes();
    return available>omnirec::Reserve;
}
void logUnloadMemory(const char *phase) {
    u64 total=0,used=0;
    if(R_SUCCEEDED(svc::GetSystemInfo(&total,svc::SystemInfoType_TotalPhysicalMemorySize,svc::InvalidHandle,2)) &&
       R_SUCCEEDED(svc::GetSystemInfo(&used,svc::SystemInfoType_UsedPhysicalMemorySize,svc::InvalidHandle,2)) && total>=used)
        LogLine("unload: %s system_free_kib=%llu",phase,(unsigned long long)((total-used)/1024));
    else LogLine("unload: %s pool unavailable",phase);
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
        const bool idle=DonorIdle();
        const bool hudDone=(drain::reconnectable && !dotLive) || processGone(0x420000000524543Cull);
        const bool sessionDone=processGone(0x420000000524543Bull);
        const bool gone=!total && idle && hudDone && sessionDone;
        {
            std::scoped_lock lk(mutex);
            if(token!=drain::generation || !drain::closed || background) return;
            static unsigned lastToken=0,lastWait=~0u,lastCounts[std::size(drain::entries)]{};
            const unsigned wait=(!idle?1:0)|(!hudDone?2:0)|(!sessionDone?4:0)|(g_tx_net.load()?8:0);
            bool changed=drain::connections.exchange(total)!=total || lastToken!=token || lastWait!=wait;
            for(size_t j=0;j<drain::used;++j) {
                if(counts[j]!=lastCounts[j]) changed=true;
                lastCounts[j]=counts[j];
            }
            if(changed) {
                lastToken=token;
                lastWait=wait;
                LogLine("unload: waiting donor=%u hud=%u module_B=%u encoder=%u",
                        unsigned(!idle),unsigned(!hudDone),unsigned(!sessionDone),unsigned(g_tx_net.load()));
                LogLine("unload: %u pending/live sessions",total);
                for(size_t j=0;j<drain::used;++j)
                    if(counts[j]) LogLine("unload: %.8s pool=%u",drain::entries[j].name.name,counts[j]);
            }
            if(!gone || active || pending || g_tx_net.load() || menuCommand.load()) {
                if(changed) LogWriteHeldNow();
                return;
            }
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
    logUnloadMemory("before_core_exit");
    LogEndSession();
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
    unsigned stopSeconds=0;
    for(;;) {
        // A pause/resume can only be accepted after the first frame. Keep the
        // existing idle and countdown sleeps, and retain the maintenance timeout.
        if(active.load()) os::TimedWaitEvent(&commandWake,TimeSpan::FromMilliSeconds(100));
        else os::SleepThread(TimeSpan::FromMilliSeconds(pending?20:100));
        const u64 now=nowMs();
        pollUnload(now);
        // A crashed display client must not leave hotkeys enabled indefinitely.
        // Check PM only after a missing heartbeat, never while saving or recording.
        const auto beat=lastControllerPoll.load();
        if(background && beat && now>beat+3000 && !active && !pending && !g_tx_net.load()) {
            if(processGone(0x420000000524543Cull) && beat==lastControllerPoll.load()) {
                if(!omnirec::setBackground(0)) dotLive=false;
            }
        }
        const auto request=menuCommand.exchange(0);
        const auto command=request&255;
        const bool start=command==1, end=command==2;
        const auto toggle=keyRequest.exchange(0);
        // Reuse the existing control tick and the HUD's pause-adjusted clock.
        // No timer thread, per-frame SD checks or new wakeups.
        if(end || (toggle && active) || limitReached(stopSeconds,now)) {
            std::scoped_lock lk(mutex);
            if(active) {
                if(end || toggle) ::omnirec::feedback::owner.store((end?request:toggle)>>8);
                stop(nullptr);
            }
            continue;
        }
        if(command==omnirec::PauseRecording || command==omnirec::ResumeRecording || resumeQueued) {
            std::scoped_lock lk(mutex);
            pauseControl(command,request>>8);
        }
        if((start || toggle) && !pending && !active && !g_tx_net.load()) {
            // A shortcut may start the first recording after a language change.
            loadLaunchMask();
            std::scoped_lock lk(mutex);
            if(!background.load()) continue;
            ::omnirec::feedback::owner.store((start?request:toggle)>>8);
            if(!enough()) { ::omnirec::feedback::notify(::omnirec::feedback::Failed); rec.sink.status("SD error or low space"); continue; }
            auto suppressed=Session::Suppressed;
            session.compare_exchange_strong(suppressed,Session::Cold);
            stopUntil=0;
            menuSave=false;
            cancelledAt=0;
            const auto seconds=omnirec::countdown(settings.load());
            deadline.start(nowMs()+seconds*1000);
            ::omnirec::feedback::notify(seconds ? ::omnirec::feedback::Countdown : ::omnirec::feedback::Count);
            const bool sound=!(settings.load()&8);
            if(sound) ++audioSession;
            pending=true;
            if(sound) WakeGameAudio();

            rec.sink.status("Preparing");
        }
        // Service a woken command before periodic HID/SD work.
        if(now>=mappingAt && background.load()) {
            mappingAt=now+2000;
            std::scoped_lock lk(mutex);
            if(background && captureButton.needsPoll()) {
                const bool wanted=captureButton.wantsMapping();
                if(!captureButton.set(wanted,true) && wanted) {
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
        if(pending) {
            // Serialize the last countdown tick with cancellation. Both the
            // overlay and the HUD present this same absolute deadline.
            std::scoped_lock lk(mutex);
            if(!pending || !countdownReady(nowMs())) continue;
            // A Y preview requested during the countdown ends at the waiting
            // transition. Start feedback belongs to the first accepted frame.
            if(::omnirec::feedback::previewing) ::omnirec::feedback::notify();
            os::GenerateRandomBytes(rec.recordingId,sizeof rec.recordingId);
            rec.metrics={};
            rec.partIndex=0;
            rec.saved=false;
            rec.totalMediaMs=0; rec.ended={};
            current=settings.load();
            rec.rate=omnirec::fps(current.load());
            rec.soundEnabled=!(current.load()&8);
            rec.mp4=useMp4.load();
            stopSeconds=timerSeconds;
            ::omnirec::captureDebug.begin();
            LogLine("record: start format=%s max_height=%u fps_limit=%u audio=%u layers=0x%02x stop_sec=%u",
                    rec.mp4?"mp4":"mkv",omnirec::resolution(current.load()),rec.rate,unsigned(rec.soundEnabled),unsigned(recordedLayers.load()),
                    stopSeconds);
            rec.sink.reset(omnirec::naming(current.load()),rec.mp4);
            ViewerLockSize(true);
            firstFrameMs=0;
            elapsed=0;
            rec.sink.status("Starting capture");
            g_viewer_key_request=true;
            spaceAt=now+3000;
            active=true;
            pending=false;
            deadline.start(0);
        }
        if(now>=spaceAt) {
            const u64 freeNow=cardFreeBytes();
            std::scoped_lock lk(mutex);
            available=freeNow;
            spaceAt=now+(active?3000:30000);
            if(available<=omnirec::Reserve && active) stop("SD error or low space");
            else if(active && suspended) {
                if(rec.sink.failed.load()) stop("Write failed");
            }
            else if(active && rec.opened && ((rec.sink.syncRoom() && !rec.checkpoint()) ||
                    !rec.sink.periodicSync())) stop("Write failed");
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
    os::InitializeEvent(&commandWake,false,os::EventClearMode_AutoClear);
    os::InitializeEvent(&resumeWake,false,os::EventClearMode_AutoClear);
    auto &sink=rec.sink;
    os::InitializeEvent(&sink.queued,false,os::EventClearMode_AutoClear);
    os::InitializeEvent(&sink.completed,false,os::EventClearMode_AutoClear);
    if(R_SUCCEEDED(os::CreateThread(&writerThread,Storage::writer,&sink,writerStack,sizeof writerStack,ThreadBasePriority()))) {
        sink.async=true;
        os::SetThreadNamePointer(&writerThread,"OmniRec.Write");
        os::StartThread(&writerThread);
        NoteThread(&writerThread);
    } else LogLine("storage: using synchronous writes");
    os::SetThreadNamePointer(&thread,"OmniRec.SD");
    os::StartThread(&thread);
    NoteThread(&thread);
}
bool NetClientPresent() { return active.load() && !suspended.load(); }
u64 GameAudioSession() {
    if(!pending.load() && !NetClientPresent()) return 0;
    return settings.load()&8 ? 0 : audioSession.load();
}
u32 NetIp() { return 0; }
bool NetSendBuffer(const void *data,size_t len,u64 capturedUs) {
    std::scoped_lock lk(mutex);
    if(!NetClientPresent()) return false;
    const bool wasWaiting=rec.waiting;
    const auto priorFrame=rec.metrics.lastFrameUs;
    const auto prevGaps=rec.metrics.gapCount;
    const auto prevPart=rec.partIndex;
    const auto pid=g_live_pid.load();
    using Metric=nxrec::Recorder::Metrics;
    rec.metrics.scene=!pid?Metric::Home:pid==g_applet_target_pid.load()?Metric::Album:Metric::Game;
    if(!rec.receive(static_cast<const u8 *>(data),len,capturedUs?capturedUs:armTicksToNs(armGetSystemTick())/1000)) {
        stop("Stream or write error");
        return false;
    }
    if(logging && rec.partIndex!=prevPart)
        LogLine("record: part=%u first frame %ux%u",rec.partIndex,rec.width,rec.height);
    if(logging && rec.metrics.gapCount!=prevGaps)
        LogLine("record: video resumed frame=%" PRIu64 " gap_ms=%" PRIu64,rec.metrics.frames,(rec.metrics.lastFrameUs-priorFrame)/1000);
    if(rec.opened && !firstFrameMs.load()) {
        ::omnirec::feedback::notify(::omnirec::feedback::Start);
        firstFrameMs=armTicksToNs(rec.sink.started)/1000000;
        dotWanted=!(current.load()&256);
    }
    if(wasWaiting && !rec.waiting && rec.opened) {
        if(const auto cut=frozenMs.load()) {
            firstFrameMs=nowMs()-cut;
            frozenMs=0;
            ::omnirec::feedback::notify(::omnirec::feedback::Resume);
            if(logging) LogLine("record: resumed at_ms=%" PRIu64 " part=%u",uint64_t(cut),rec.partIndex);
        }
    }
    if(!wasWaiting && rec.waiting) g_viewer_key_request=true;
    return true;
}
bool NetPostAsync(const void *data,size_t len) {
    sent=len;
    return NetSendBuffer(data,len);
}
bool NetWaitAsync(size_t *out) { if(out) *out=sent; return NetClientPresent(); }
void NetDropClient(const char *) {}
void RecordingStreamEnded() {
    // Publish teardown before checking the request. Together with the reverse
    // order in pauseControl, this covers both sides of a rapid resume race.
    if(g_tx_net.exchange(false) && resumeQueued.load()) os::SignalEvent(&commandWake);
}
void WaitForRecordingResume(u32 ms) {
    const auto timeout=TimeSpan::FromMilliSeconds(ms);
    if(active.load()) os::TimedWaitEvent(&resumeWake,timeout);
    else os::SleepThread(timeout);
}
bool RecordingRoom() {
    return rec.sink.room();
}
u32 NetBusyPercent() {
    std::scoped_lock lk(mutex);
    return active?rec.sink.utilization():0;
}
bool TryExpandRecordingStage(u8 *base,size_t size) {
    std::scoped_lock lk(mutex);
    auto &sink=rec.sink;
    // Never drain a congested queue for a speculative expansion.
    return active && sink.expand(base,size);
}
void RecordingStage(u8 *base,size_t size) {
    std::scoped_lock lk(mutex);
    if(!active && base) return;
    if(!rec.sink.changeRing(base,size) && active) stop("Write failed");
}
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
    // Session-only. Auto-start is a separate settings request.
    const bool block=enable && shortcut::Set::unpack(shortcutBits.load()).usesCapture();
    // On boot the controllers can enumerate after the launcher starts.
    if(enable) LogSession(logging);
    captureFailed=false;
    if(!captureButton.set(block,block)) {
        if(!enable) return 5;
        captureFailed=true;
        LogLine("capture: mapping failed, system actions unchanged");
    }
    if(!enable) {
        LogBeginDrain();
        logUnloadMemory("requested");
    }
    keyRequest=0;
    ams::drain::request(!enable);
    if(!enable) { cancelledAt=0; feedback::notify(); }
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
// SM asks under its global lock. Never use IPC or take the recorder mutex here.
// An idle overlay (notably ovl-sysmodules) must not pin the recorder it stops.
bool trackLoaderDisplay() {
    return !openingDisplay() && (active.load() || pending.load() || dotLive.load() ||
           (stopUntil.load()>nowMs() && !menuSave.load()));
}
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
    i.videoFlags=useMp4.load() | (recordedLayers.load()<<1) | (suspended?128:0);
    const bool waiting=captureButton.wantsMapping() && !captureButton.active();
    const auto record=shortcutConfig().action[shortcut::Record];
    i.captureStatus=(record.click()?record.taps:0) | ((captureFailed || waiting)?4:0);
    i.connections=ams::drain::connections.load();
    i.enabled=background.load();
    i.busy=backgroundBusy();
    i.active=pending?2:active.load();
    if(i.active==1) std::memcpy(i.recordingId,rec.recordingId,sizeof i.recordingId);
    const auto part=rec.sink.position();
    i.bytes=static_cast<uint32_t>(part);
    i.total=rec.sink.previousBytes+part;
    i.stopSeconds=timerSeconds;
    i.seconds=pending?0:active?duration():elapsed;
    i.freeBytes=available;
    i.config=showRecord(settings.load(),record);
    i.height=rec.opened?rec.height:0;
    i.fps10=rec.opened&&!rec.waiting?g_live_fps_x10.load():0;
    // Never replace countdown, live recording or the final save/error message.
    const char *wait=i.active==1 && !suspended && (!rec.opened || rec.waiting) ? CaptureWaitStatus() : nullptr;
    if(wait) std::snprintf(i.status,sizeof i.status,"%s",wait);
    else std::memcpy(i.status,rec.sink.message,sizeof i.status);
    return i;
}
static unsigned probeControllerLight(unsigned slot) {
    using namespace feedback;
    if(!hidGetSharedmemAddr() || !retainLightService()) return ProbeDeferred;
    ProbeResult result=ProbeDeferred;
    Controller::lightTarget(slot,[&](HidsysUniquePadId id,HidsysUniquePadType) {
        result=Controller::probeLight(id);
        return true;
    });
    hidsysExit();
    return result;
}
uint32_t configure(uint64_t request) {
    using namespace ams;
    std::scoped_lock lk(mutex);
    if(drain::committed) return 3;
    if(request==(feedback::ProbeLight|1) || request==(feedback::ProbeLight|9)) {
        if(active || pending || !feedback::canProbeLight()) return feedback::ProbeDeferred;
        return probeControllerLight(request&15);
    }
    if(request==feedback::PreviewStatus) return feedback::previewResult.load();
    if(request==feedback::EndPreview) { feedback::endPreview(nowMs()); return 0; }
    if((request>>56)==(feedback::Preview>>56)) {
        if(feedback::mode==feedback::Mode::Off) return feedback::ModeLocked;
        unsigned scene;
        feedback::Effect effect{};
        const unsigned source=(request>>40)&15;
        if(source>9 || !feedback::decode(request&~(15ull<<40),scene,effect,feedback::Preview)) return 2;
        const auto seconds=scene==feedback::Countdown?countdown(ams::mitm::applet::settings.load()):0;
        if(scene==feedback::Countdown && !seconds) feedback::endPreview(nowMs());
        else feedback::preview(effect,seconds,nowMs(),source);
        return 0;
    }
    // Serialize all persistent edits with start/stop, including picker
    // autosaves and display preferences from an already open overlay.
    if(active || pending || g_tx_net.load() || menuCommand.load() ||
       (finishScene==5 && nowMs()<stopUntil.load())) return 1;
    if(ini::viewRequest(request)) return ini::saveView<RecordingFile>(request)?0:3;
    if(request==ini::BootOn || request==ini::BootOff)
        return RecordingFile::setBoot(request==ini::BootOn)?0:3;
    if(feedback::isModeRequest(request)) {
        const auto next=feedback::Mode(uint8_t(request));
        if(!ini::setFeedbackMode<RecordingFile>(next,&feedback::profile)) return 3;
        feedback::mode=next;
        feedback::notify(); // Cancel a pending preview or the previous save cue.
        feedback::refreshRouting();
        return 0;
    }
    if((request>>56)==(feedback::Command>>56)) {
        if(feedback::mode!=feedback::Mode::Custom) return feedback::ModeLocked;
        unsigned scene;
        feedback::Effect effect{};
        if(!feedback::decode(request,scene,effect)) return 2;
        if(!ini::setEffect<RecordingFile>(scene,effect)) return 3;
        feedback::profile.scenes[scene]=effect;
        feedback::refreshRouting();
        return 0;
    }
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
    const auto saved=shortcut::Set::unpack(shortcutBits.load());
    Preferences prefs{ams::mitm::applet::settings.load(),countAlpha.load(),useMp4.load(),
                      gapStep.load(),recordedLayers.load(),saved,timerSeconds};
    if(!applyUpdate(prefs,request)) return 2;
    if((request>>56)==shortcut::Option) {
        const auto blocked=reservedKeys.load()|blockedBy(launchMask.load());
        for(unsigned i=0;i<shortcut::Count;++i) {
            const auto b=prefs.bindings.action[i];
            if(b.enabled() && (blocked&(1u<<b.key)) && b.bits()!=saved.action[i].bits()) return 4;
        }
    }
    const bool previous=captureButton.wantsMapping();
    const bool wanted=background.load() && prefs.bindings.usesCapture();
    if(previous!=wanted && !captureButton.set(wanted)) {
        captureFailed=true;
        return 5;
    }
    if(!saveSettings(prefs)) {
        if(previous!=wanted && !captureButton.set(previous)) {captureFailed=true;return 5;}
        return 3;
    }
    if(previous!=wanted) captureFailed=false;
    shortcutBits=prefs.bindings.pack();
    gapStep=prefs.gapStep;
    countAlpha=prefs.countdownAlpha;
    useMp4=prefs.mp4;
    timerSeconds=prefs.stopSeconds;
    recordedLayers=prefs.layers;
    ams::mitm::applet::settings=prefs.config;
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
static uint32_t scenePacket(uint64_t now,bool forMenu=false) {
    if(const auto cancel=cancelPacket(now)) return cancel;
    // Bits 0..3 hold the scene, 4..10 the transparency percentage. For save cards bit 31
    // skips the return flight when there was no recording capsule.
    const auto end=stopUntil.load();
    if(end>now) return finishScene.load()|finishStyle.load()|((finalSeconds.load()&0xfffff)<<11);
    // The menu follows the first accepted frame even with the external HUD off.
    const bool live=forMenu ? active.load() && firstFrameMs.load() : dotWanted.load();
    if(active && !live && (forMenu || !(current.load()&256)))
        return 4|(omnirec::transparency(current.load())<<4);
    const auto until=deadline.until(now);
    const auto state=visual(now,until,live,false);
    if(state==4 && (settings.load()&256)) return 0;
    if(state>=11 && state<=15) {
        // Progress is tied to the recording deadline, not to the helper's startup time.
        return state|(countAlpha.load()<<4)|(static_cast<u32>(until-now)<<11)|(omnirec::countdown(settings.load())<<24);
    }
    if(state==1) {
        const auto cut=frozenMs.load(),start=firstFrameMs.load();
        const auto ms=cut?cut:now>start?now-start:0;
        return (cut?3u:state)|(omnirec::transparency(current.load())<<4)|(static_cast<u32>(ms/1000)<<11);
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
    if(!recordsLayer(VideoLayer::Badge) || !active.load() || suspended.load()) return 0;
    const auto cut=frozenMs.load(),start=firstFrameMs.load(),now=nowMs();
    const auto raw=current.load();
    if(!start || now<start || transparency(raw)>=100) return 0;
    return 0x80000000u | (position(raw)<<26) | (transparency(raw)<<19) |
           uint32_t(((cut?cut:now-start)/1000)%360000);
}
bool ownMenuVisible() { return menuWatching.load() && menuVisible(nowMs()); }
bool recordingOpen() { return active.load(); }
bool captureRunning() { return recordingOpen() && !suspended.load(); }
bool wantsMenuFrame() { return captureRunning() && recordsLayer(VideoLayer::Menu); }
uint32_t menuPacket() {
    const auto now=nowMs();
    const bool watching=menuWatching.load() && menuVisible(now);
    reserveMenu(now+350);
    const auto packet=scenePacket(now,true);
    const auto scene=packet&15;
    if(scene<5 || scene>8) {
        menuWatching=true;
        // A Y preview must never replace the real countdown or its rewind.
        if(scene>=10) return packet;
        // Scene 2 is menu-only. Keep bit 31 for recording the menu itself.
        if(const auto ring=feedback::previewRing(now))
            return 2u|(ring<<11)|(wantsMenuFrame()?0x80000000u:0u);
        // Bit 31 is available only in live/hidden/waiting menu packets.
        if((scene==0 || scene==1 || scene==3 || scene==4) && wantsMenuFrame()) return packet|0x80000000u;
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
    if(!packet) return 0;
    const unsigned scene=packet&15;
    const auto fromPause=scene>=5 && scene<=8 && finishPaused.load();
    return omniHudEncode(packet)|(fromPause?OMNI_HUD_PAUSED:0)|(uint64_t(omnirec::position(raw))<<32)|
           (uint64_t(countAlpha.load())<<40)|(uint64_t(omnirec::transparency(raw))<<48)|
           (uint64_t(hudLanguage.load())<<56);
}
enum class Gesture { Press, Release, Complete };
static void countdownGesture(CountdownClock::Input source,Gesture event,unsigned slot=0) {
    if(!pending.load()) return;
    std::scoped_lock lk(mutex);
    if(!pending || active) return;
    const auto now=nowMs();
    if(event==Gesture::Press) { deadline.press(source,now); return; }
    if(event==Gesture::Release) { deadline.release(source,now); return; }
    // Only a gesture that began on this countdown may cancel it.
    if(!deadline.held(source) || deadline.until(now)<=now) return;
    const auto left=deadline.until(now)-now;
    feedback::owner.store(slot);
    feedback::notify(feedback::Cancel);
    cancelledAt=(now<<13)|(uint64_t(countdown(settings.load()))<<10)|((left+4)/5);
    deadline.start(0);
    pending=false;
    rec.sink.status("Ready");
}
void menuAction(uint32_t request) {
    const unsigned source=request>>8;
    if(source>9) return;
    const auto command=request&255;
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
                         command==5?Gesture::Press:Gesture::Release,source);
        return;
    }
    if(pending.load()) return;
    if(command==PauseRecording || command==ResumeRecording) {
        if(active && firstFrameMs.load()) {
            u32 empty=0;
            if(menuCommand.compare_exchange_strong(empty,request))
                ams::os::SignalEvent(&commandWake);
        }
        return;
    }
    if((command==1 && !active) || (command==2 && active)) {
        if(command==2) menuSave=true;
        reserveMenu(nowMs()+350);
        menuCommand=request;
    }
}
bool sessionEnabled() { return background.load(); }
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
static constinit std::atomic<uint32_t> menuWakeCount{0};
uint32_t menuWakeSequence() { return menuWakeCount.load(std::memory_order_relaxed); }
bool menuKeys(uint32_t held) {
    static bool prev=false;
    const auto mask=launchMask.load();
    const bool down=mask && (held&mask)==mask;
    if(down && !prev) {
        reserveMenu(nowMs()+1000);
        menuWakeCount.fetch_add(1, std::memory_order_relaxed);
        auto old=session.load();
        if((active || pending) && old!=Session::Tracked)
            session.compare_exchange_strong(old,old==Session::Cold?Session::Suppressed:Session::Cold);
    }
    prev=down;
    return down;
}
uint32_t captureMapping(uint64_t pad) {
    if(!background.load()) return MappingInactive;
    return captureButton.mappingResult(HidsysUniquePadId{pad});
}
uint64_t feedbackDeadline(uint64_t now) { return deadline.until(now); }
bool retainLightService() { return captureButton.retainLightService(); }
bool captureHeld(bool shared,bool allowTap,bool& fast,unsigned& hint,unsigned& event,const shortcut::Set& set) {
    return captureButton.read(shared,allowTap,nowMs(),fast,set.tapMask(),gapMs(gapStep.load()),event,hint,set.pack());
}
shortcut::Set shortcutConfig() {
    auto set=shortcut::Set::unpack(shortcutBits.load());
    const auto launch=launchMask.load(),reserved=reservedKeys.load();
    const bool enabled=background.load();
    for(auto& b:set.action)
        if(!enabled || (reserved&(1u<<b.key)) || conflicts(b.key,launch)) b.trigger=shortcut::Off;
    return set;
}
void replayShortcutInput() { if(background.load()) captureButton.replay(nowMs()); }
void pauseShortcutInput(unsigned source) {
    if(active.load() && firstFrameMs.load())
        menuAction((suspended.load()?ResumeRecording:PauseRecording)|(source<<8));
}
void shortcutInput(bool down,bool completed,unsigned source) {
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
        countdownGesture(CountdownClock::Shortcut,Gesture::Complete,source);
        cancelling=false;
    } else if(background.load() && !pending.load()) keyRequest=1u|(source<<8);
}
}

namespace ams::mitm::applet {
    bool TrackLoaderDisplay() { return ::omnirec::trackLoaderDisplay(); }
}
