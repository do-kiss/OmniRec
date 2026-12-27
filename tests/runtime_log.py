"""Run the production logger with a fake Switch clock and exclusive SD creation."""
from pathlib import Path
import subprocess,tempfile
src=Path(__file__).resolve().parents[1]/"sysmodules/sys-omnirec/source"
text=(src/"logger.cpp").read_text()
body=text[text.index("        constexpr char LogDir"):text.index("        Clock readClock()")]
body+='''
        Clock readClock(){
            Clock c{};
            c.stamp.set(1797609598,2026,12,18,23,59,58,28800);
            c.seconds=86398;
            c.offset=28800;
            c.ms=1000;
            return c;
        }
'''
body+=text[text.index("        void syncClock"):text.index("        void AppendToLog")]
body+='''
        void AppendToLog(const char *data,size_t n) {files.at(LogPath).append(data,n);}
        unsigned g_held_dropped=0;
        bool streaming=false;
        bool Quiet(){return streaming;}
        bool StreamQuiet(){return streaming;}
        u64 g_held_tick=0,GameFlushNs=60000000000ULL;
'''
body+=text[text.index("        constexpr size_t HeadKeep"):text.index("    constinit bool g_release_mode")]
body+=text[text.index("    void LogSyncClock"):text.index("    // Report only")]
stub=r'''
#include "timestamps.hpp"
#include "control.h"
#include "omni_version.h"
#include <cassert>
#include <map>
#include <mutex>
#include <string>
#include <cstdarg>
using u32=uint32_t;using u64=uint64_t;using s64=int64_t;using Result=int;
#define R_SUCCEEDED(x) ((x)==0)
namespace os {using SdkMutex=std::mutex;}
u64 ticks=1000000000;
u64 armGetSystemTick(){return ticks;}
u64 armTicksToNs(u64 x){return x;}
std::map<std::string,std::string> files;
namespace fs {
    int dirs=0;
    struct FileTimeStampRaw {s64 modify;bool is_local_time;};
    namespace impl {int GetFileTimeStampRawForDebug(FileTimeStampRaw*,const char*){return 1;}}
    namespace ResultPathAlreadyExists {bool Includes(int x){return x==2;}}
    int CreateDirectory(const char*){++dirs;return 0;}
    int CreateFile(const char* path,int){return files.emplace(path,"").second?0:2;}
}
void LogLine(const char*,...);
namespace {
'''
test=r'''
int main(){
    LogSession(false);LogMark("off");LogSyncClock();
    assert(files.empty() && !fs::dirs);
    assert(LogEnable(true));
    std::string first="sdmc:/config/OmniRec/log/OmniRec_2026-12-18_23-59-58.txt";
    assert(files.count(first));
    ticks+=3000000000;
    LogLine("after midnight");
    assert(files.at(first).find("[00:00:01]")!=std::string::npos);
    // Replay an uninterrupted source setup burst larger than the old 12 KiB.
    streaming=true;
    for(unsigned i=0;i<140;++i) LogLine("burst=%03u %064u",i,i);
    assert(!g_held_dropped && g_defer_len>12288);
    LogPressureCheck();
    assert(!g_defer_len && files.at(first).find("burst=139")!=std::string::npos);
    streaming=false;
    LogDefer(true);LogLine("buffered");LogEnable(false);
    auto old=files.at(first);
    assert(old.find("buffered")!=std::string::npos);
    LogLine("off");LogMark("off");LogSyncClock();
    assert(old==files.at(first));
    assert(LogEnable(true));LogLine("resume");
    LogDefer(true);
    for(unsigned i=0;i<500;++i){LogLine("batch %u",i);LogPressureCheck();}
    LogBeginDrain();LogLine("ignore this");LogLine("unload: finished");LogEndSession();
    assert(files.at(first).find("batch 499")!=std::string::npos && files.at(first).find("batch 0")!=std::string::npos);
    assert(files.at(first).find("ignore this")==std::string::npos && files.at(first).find("unload: finished")!=std::string::npos);
    assert(files.size()==1 && files.at(first).find("resume")!=std::string::npos);
    old=files.at(first);
    LogSession(true);LogMark("new");LogEndSession();
    assert(files.size()==2 && old==files.at(first));
    assert(files.at("sdmc:/config/OmniRec/log/OmniRec_2026-12-18_23-59-58_001.txt").find("new")!=std::string::npos);
    LogSession(false);LogLine("off");LogEndSession();assert(files.size()==2);
    LogSession(true);LogBeginDrain();LogLine("unload: waiting");LogSession(true);
    LogLine("reopened");LogEndSession();
    assert(files.size()==4);
    assert(files.at("sdmc:/config/OmniRec/log/OmniRec_2026-12-18_23-59-58_002.txt").find("unload: waiting")!=std::string::npos);
    assert(files.at("sdmc:/config/OmniRec/log/OmniRec_2026-12-18_23-59-58_003.txt").find("reopened")!=std::string::npos);
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/"sessions.cpp"
    cpp.write_text(stub+body+test)
    subprocess.run(["c++","-std=c++20","-I",Path(__file__).resolve().parents[1]/'common',"-I",str(src),str(cpp),"-o",d+"/test"],check=True)
    subprocess.run([d+"/test"],check=True)
print("Log: default off, local time, midnight, flush, resume, immutable history and same-second restart OK")
