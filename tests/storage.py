"""Run the production Storage path using file-backed substitutes for Switch FS/clock."""
from pathlib import Path
import tempfile,subprocess
src=Path("../sysmodules/sys-omnirec/source").resolve()
s=(src/"recording_output.cpp").read_text()
body=s[s.index("struct Storage {"):s.index("    static omnirec::dates::Stamp clockNow()")]
body+="""
    static omnirec::dates::Stamp clockNow(){
        omnirec::dates::Stamp t{};
        t.set(1797609598,2026,12,18,23,59,58,28800);
        return t;
    }
    u8 buffer[192*1024]{};
"""
body+=s[s.index("    using Path="):s.index("};\n}\nusing Sink")+3]
stub=r'''
#include "timestamps.hpp"
#include "mp4.hpp"
#include "filenames.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <unistd.h>
using u64=uint64_t; using s64=int64_t; using u8=uint8_t;
#define ROOT "."
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
#include <condition_variable>
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>
#include <chrono>
namespace os {
using SdkMutex=std::mutex;
struct EventType {std::mutex lock;std::condition_variable cv;bool signalled=false;};
void WaitEvent(EventType* e){
    std::unique_lock lock(e->lock);
    e->cv.wait(lock,[&]{return e->signalled;});
    e->signalled=false;
}
void SignalEvent(EventType* e){
    std::lock_guard lock(e->lock);
    e->signalled=true;
    e->cv.notify_one();
}
}
u64 armGetSystemTick(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
u64 armTicksToNs(u64 x){return x;}
namespace fs {
using FileHandle=FILE*; using DirectoryEntryType=int;
constexpr int OpenMode_Read=4, OpenMode_Write=1, OpenMode_AllowAppend=2;
enum class WriteOption {None};
int GetEntryType(int*,const char*p){return !std::filesystem::exists(p);}
int RenameFile(const char*a,const char*b){return std::filesystem::exists(b)?1:rename(a,b);}
int CreateFile(const char*p,int){FILE*f=fopen(p,"wbx");return f?fclose(f):1;}
int DeleteFile(const char*p){return remove(p);}
int OpenFile(FILE**f,const char*p,int){*f=fopen(p,"r+b");return !*f;}
int ReadFile(size_t*got,FILE*f,s64 at,void*buf,size_t n) {
    if(fseek(f,at,SEEK_SET)) return 1;
    *got=fread(buf,1,n,f);
    return ferror(f);
}
bool failWrite=false, failFlush=false, failReserve=false;
int SetFileSize(FILE*f,s64 n) {
    if(failReserve) return 1;
    return fflush(f) || ftruncate(fileno(f),n);
}
std::atomic<bool> injectPause{},paused{};
int WriteFile(FILE*f,s64 at,const void*buf,size_t n,WriteOption){
    if(failWrite) return 1;
    if(injectPause.exchange(false)){
        paused=true;
        std::this_thread::sleep_for(std::chrono::milliseconds(258));
        paused=false;
    }
    return fseek(f,at,SEEK_SET) || fwrite(buf,1,n,f)!=n;
}
int FlushFile(FILE*f){return failFlush || fflush(f);}
void CloseFile(FILE*f){fclose(f);}
}
'''
check=r'''
int main(){
    using namespace omnirec::names;
    omnirec::dates::Stamp stop{};
    stop.set(1797613200,2026,12,19,1,0,0,28800);
    for(bool mp4:{false,true}) for(unsigned mask:{0u,NoPrefix}) for(unsigned rule=mask;rule<mask+Count;rule++) for(unsigned count:{1u,2u,3u}){
        auto dir=(mp4?"mp4":"mkv")+std::to_string(rule)+"-"+std::to_string(count);
        std::filesystem::create_directory(dir);
        std::filesystem::current_path(dir);
        Storage s{};
        s.reset(rule,mp4);
        for(unsigned n=1;n<=count;n++){
            assert(s.open());
            assert((!strncmp(s.prefix,"OmniRec",7)||!strncmp(s.prefix,"OR_",3))==prefixed(rule));
            if(n==1 || n==2)assert(s.exists(s.prefix,0) && !s.exists(s.prefix,1));
            assert(s.append("data",4) && s.close());
            if(n>=2)assert(!s.exists(s.prefix,0) && s.exists(s.prefix,1) && s.exists(s.prefix,n));
        }
        assert(s.finishNames(rule,stop,259000));
        Stem expected{};
        const char *values[]={"20261218235958","20261219010000","000419","2026121823595820261219010000"};
        assert(stem(expected,rule,values[basis(rule)]));
        assert(!strcmp(expected,s.finalStem[0]?s.finalStem:s.prefix));
        assert((!strncmp(expected,"OmniRec",7)||!strncmp(expected,"OR_",3))==prefixed(rule));
        for(unsigned n=1;n<=count;n++)assert(s.exists(expected,count==1?0:n));
        unsigned files=0;
        for(auto &file:std::filesystem::directory_iterator(".")){assert(file.path().extension()==(mp4?".mp4":".mkv"));assert(file.file_size()==4);++files;}
        assert(files==count);
        std::filesystem::current_path("..");
    }
    // Every tail alignment, including both sides of the suffix and wrap.
    {
        Storage q{};
        q.async=true;
        const size_t block=sizeof(q.buffer);
        std::vector<u8> bank(67*block);
        for(size_t tail=0;tail<67;++tail) for(size_t n=0;n<=22;++n) {
            q.produced=tail+n;
            q.consumed=tail;
            q.depth=67; q.bias=0; q.ring=bank.data();
            q.fill=n<22?17:0;
            for(size_t i=0;i<n+(q.fill!=0);++i) {
                const auto j=q.slot(tail+i);
                q.jobs[j]={s64(i),17,i%2!=0,tail+i};
                memset(q.ring+j*block,int(i+1),17);
            }
            assert(q.changeRing(bank.data()+45*block,22*block));
            for(size_t i=0;i<n+(q.fill!=0);++i) {
                const auto j=q.slot(tail+i);
                assert(q.ring[j*block+16]==i+1);
                if(i<n) assert(q.jobs[j].queuedAt==tail+i && q.jobs[j].sync==(i%2!=0));
            }
        }
        puts("VIC reclaim: 1541 tail/occupancy combinations OK");
    }
    Storage s{};
    s.async=true;
    std::atomic<bool> quit{};
    std::thread t([&]{
        while(true) {
            os::WaitEvent(&s.queued);
            if(quit) return;
            std::this_thread::sleep_for(std::chrono::microseconds(50));
            s.consume();
        }
    });
    std::vector<u8> stage(11*sizeof(s.buffer)+32,0xa5);
    s.reset(0,true);
    assert(s.changeRing(stage.data(),stage.size()) && s.ring);

    // Simulate a busy SD writer when VIC needs its copy surface back.
    // Preserve an existing partial head across expansion and verify all
    // payloads after overwriting the released surface and wrapping twice.
    constexpr size_t surface=8847360;
    std::vector<u8> combined(surface+2*0x220000+64,0x5a);
    assert(s.changeRing(combined.data()+surface,2*0x220000) && s.depth==22);
    assert(s.open());
    std::vector<u8> video(52*sizeof(s.buffer)+7153);
    for(size_t i=0;i<video.size();++i)video[i]=u8(i*13+i/65537);
    assert(s.append(video.data(),137));
    assert(s.expand(combined.data(),combined.size()-64) && s.depth==67);
    fs::injectPause=true;
    assert(s.append(video.data()+137,sizeof(s.buffer)-137));
    while(!fs::paused) std::this_thread::yield();
    assert(s.append(video.data()+sizeof(s.buffer),video.size()-sizeof(s.buffer)));
    assert(fs::paused && s.peak==52 && !s.waits && s.startWaits==0);
    assert(s.changeRing(combined.data()+surface,2*0x220000) && s.backlog()<=21 && s.depth==22);
    std::fill(combined.begin(),combined.begin()+surface,0xa5);
    assert(s.drain() && s.expand(combined.data(),combined.size()-64));
    fs::injectPause=true;
    const size_t prefixBytes=20*sizeof(s.buffer)+713;
    assert(s.append(video.data(),prefixBytes));
    while(!fs::paused) std::this_thread::yield();
    assert(s.changeRing(combined.data()+surface,2*0x220000));
    assert(fs::paused && s.backlog()==20 && s.fill==713);
    std::fill(combined.begin(),combined.begin()+surface,0xa7);
    assert(s.append(video.data()+prefixBytes,video.size()-prefixBytes) && s.close());
    assert(s.skippedGrowth>0 && combined.back()==0x5a);
    Storage::Path capture{};
    s.filePath(capture,s.prefix,0);
    FILE *check=fopen(capture,"rb");
    std::vector<u8> payload(video.size());
    for(int i=0;i<2;++i)
        assert(check && fread(payload.data(),1,payload.size(),check)==payload.size() && payload==video);
    assert(fgetc(check)==EOF); fclose(check);
    puts("VIC loan 22->67->22: 52 queued, zero waits in burst, partial head, re-expand, reclaim during I/O, wrap and byte comparison OK");
    s.reset(0,true);
    assert(s.changeRing(stage.data(),stage.size()) && s.depth==11);

    // Replay the longest observed card stall under a burst of large frames.
    assert(s.open());
    fs::injectPause=true;
    std::vector<u8> burst(230763,0x72);
    assert(s.append(burst.data(),burst.size()));
    while(!fs::paused) std::this_thread::yield();
    for(int i=1;i<8;++i) assert(s.append(burst.data(),burst.size()));
    assert(fs::paused && s.waits==0 && s.peak>=9);
    assert(s.close() && s.maxWriteUs>=258000 && !s.backlog());
    assert(s.utilization()>0);
    printf("258 ms SD stall, eight 230763 B frames, peak %llu/11, no producer waits before close\n",(unsigned long long)s.peak);
    s.reset(0,true);
    // Same burst with a 22-slot ring. A stalled writer cannot consume
    // any slot until the pause ends. Check the last partial slot at close.
    std::vector<u8> wide(22*sizeof(s.buffer)+32,0xa5);
    assert(s.changeRing(wide.data(),wide.size()) && s.depth==22 && s.room());
    assert(s.open());
    fs::injectPause=true;
    assert(s.append(burst.data(),burst.size()));
    while(!fs::paused) std::this_thread::yield();
    for(int i=1;i<17;++i) assert(s.append(burst.data(),burst.size()));
    assert(fs::paused && !s.waits && s.startPeak>=19 && !s.room());
    assert(s.periodicSync() && s.syncNext && s.deferredSync==1);
    assert(s.close() && !s.backlog() && s.grows>=1 && s.firstJobs>=19);
    Storage::Path startup{};
    s.filePath(startup,s.prefix,0);
    assert(std::filesystem::file_size(startup)==17*burst.size() && wide.back()==0xa5);
    puts("22 slots, 17 x 230763 bytes during startup pause, no waits, exact final length OK");
    s.reset(0,false);
    fs::failReserve=true;
    assert(s.open() && s.append(burst.data(),burst.size()) && s.close());
    assert(s.growFailures==1 && !s.failed);
    s.filePath(startup,s.prefix,0);
    assert(std::filesystem::file_size(startup)==burst.size());
    fs::failReserve=false;
    s.reset(0,true);
    assert(s.changeRing(stage.data(),stage.size()) && s.depth==11);
    for(int part=0;part<3;++part) {
        assert(s.open());
        std::vector<unsigned char> expected;
        for(int i=0;i<111;++i) {
            std::vector<unsigned char> chunk((i*5531)%150000+1,i+part);
            assert(s.append(chunk.data(),chunk.size()));
            expected.insert(expected.end(),chunk.begin(),chunk.end());
            if(i%19==0) assert(s.submit(true));
            if(i==55) {
                assert(s.changeRing(nullptr,0) && !s.backlog());
                std::fill(stage.begin(),stage.end(),0xa5);
                assert(s.changeRing(stage.data(),stage.size()));
            }
            assert(s.position()==expected.size());
        }
        expected[15]=123;
        assert(s.patchEnd(15,&expected[15],1));
        assert(s.close() && !s.backlog());
        Storage::Path path{};
        s.filePath(path,s.prefix,part?part+1:0);
        FILE *in=fopen(path,"rb");
        std::vector<unsigned char> actual(expected.size());
        assert(in && fread(actual.data(),1,actual.size(),in)==actual.size() && actual==expected && fgetc(in)==EOF);
        fclose(in);
    }
    assert(s.numbered && s.peak>1 && s.peak<=11);
    assert(s.utilization()<=100);
    // Exercise every sample table beyond a complete 192 KiB writer buffer.
    // Vary frame times and chunk sizes so neither table compresses to one run.
    {
        nxrec::Mp4Writer mux;
        static_assert(sizeof(mux)<=16*1024);
        s.reset(0,true);
        assert(s.open());
        uint8_t id[16]={1},v[5]={0x65},a[8]={},sps[4]={0x67,100,0,32},pps[2]={0x68,1};
        assert(mux.start(s,true,id,1));
        constexpr unsigned count=100001;
        uint64_t us=0,pcm=0;
        for(unsigned i=0;i<count;++i){
            memcpy(v+1,&i,4);
            assert(mux.packet(s,true,true,us,60,v,5));
            unsigned n=1+i%2;
            assert(mux.packet(s,false,true,pcm,60,a,n*4));
            us+=i%2?33333:16667;
            pcm+=n;
        }
        assert(mux.finish(s,stop,us/1000,1280,720,sps,4,pps,2));
        assert(s.close() && !s.backlog());
        Storage::Path path{};
        s.filePath(path,s.prefix,0);
        std::vector<uint8_t> data(s.position());
        FILE* in=fopen(path,"rb");
        assert(in && fread(data.data(),1,data.size(),in)==data.size() && fgetc(in)==EOF);
        fclose(in);
        auto word=[&](size_t i) {
            assert(i+4<=data.size());
            return uint32_t(data[i])<<24|uint32_t(data[i+1])<<16|uint32_t(data[i+2])<<8|data[i+3];
        };
        const size_t uuid=word(0);
        const size_t mdat=uuid+word(uuid);
        assert(uuid==32 && mdat==150 && !memcmp(data.data()+mdat+4,"mdat",4));
        const size_t moov=mdat+word(mdat);
        assert(moov+8<=data.size());
        assert(!memcmp(data.data()+moov+4,"moov",4) && moov+word(moov)==data.size());
        auto table=[&](const char *type,size_t from) {
            auto it=std::search(data.begin()+from,data.end(),type,type+4);
            assert(it!=data.end());
            return size_t(it-data.begin())+8;
        };
        auto vo=table("stco",moov),ao=table("stco",vo+4*count);
        auto sync=table("stss",moov),dur=table("stts",moov),sz=table("stsz",moov)+4;
        auto chunks=table("stsc",vo+4*count);
        for(auto off:{vo,ao,sync,sz,chunks}) assert(word(off)==count);
        uint64_t ticks=0,elapsed=0;
        unsigned frame=0;
        for(unsigned j=0;j<word(dur);++j){
            auto run=word(dur+4+8*j),step=word(dur+8+8*j);
            assert(run && step);
            for(unsigned n=0;n<run;++n){
                assert(ticks==(elapsed*9+50)/100);
                ticks+=step;
                elapsed+=frame++%2?33333:16667;
            }
        }
        assert(frame==count);
        for(unsigned i=0;i<count;++i){
            auto off=word(vo+4+4*i);
            assert(word(off)==5 && !memcmp(data.data()+off+5,&i,4));
            assert(word(sz+4+4*i)==9 && word(sync+4+4*i)==i+1);
            assert(word(ao+4+4*i)>=off+9 && word(ao+4+4*i)<moov);
            assert(word(chunks+4+12*i)==i+1 && word(chunks+8+12*i)==1+i%2);
        }
        puts("MP4: 100001 variable-duration frames, six multi-batch tables, async SD and bounded scratch OK");
    }
    assert(stage.back()==0xa5);
    for(int i=0;i<2;++i){
        s.reset(0,false);assert(s.open());
        fs::failWrite=i==0;fs::failFlush=i==1;
        assert(s.append("test",4)); (void)s.submit(true);
        assert(!s.close() && !s.backlog() && s.failed);
    }
    fs::failWrite=fs::failFlush=false;
    s.reset(0,false);
    assert(s.changeRing(nullptr,0));
    assert(s.open() && s.append("fallback",8) && s.close() && !s.usedRing);
    quit=true;os::SignalEvent(&s.queued);t.join();
    puts("Async SD: slow writes, ordered banks, periodic flush, patch, split, write/flush failures OK");
    puts("144 file-backed storage runs passed, including 1/2/3 parts and midnight.");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp,"storage.cpp").write_text(stub+body+check)
    subprocess.run(["c++","-std=c++20","-I",Path(__file__).resolve().parents[1]/'common',"-I"+str(src),"storage.cpp","-o","check"],cwd=tmp,check=True)
    subprocess.run(["./check"],cwd=tmp,check=True,timeout=20)
