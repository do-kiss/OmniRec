// Exercise the actual home card with the recordings produced by test.cpp.
#include "media_details.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <memory>
using u64=uint64_t;
using s64=int64_t;
namespace hist=omnirec::history;
constexpr auto recordDir=".";
constexpr size_t FS_MAX_PATH=0x301;
#define R_VALUE(x) (x)
#define MAKERESULT(m,d) ((m)|((d)<<9))
constexpr int FsDirOpenMode_ReadFiles=0,FsOpenMode_Read=0,FsReadOption_None=0;
constexpr bool chinese=true;
const char* tr(const char* k) {return k;}
std::string recordPath(const std::string& s) {return s;}
std::string sizeText(u64 n) {return std::to_string(n);}
std::string duration(u64 n) {return std::to_string(n);}
struct FsFileSystem{} fs;
struct FsDir {size_t at=0;};
struct FsDirectoryEntry {const char *name;s64 file_size;};
using FsFile=FILE*;
unsigned reads=0,opened=0;
std::vector<std::string> names;
bool R_FAILED(int e){return e!=0;}
bool R_SUCCEEDED(int e){return e==0;}
u64 armGetSystemTick(){static u64 now=0;return now+=1100000;}
u64 armNsToTicks(u64 ns){return ns;}
FsFileSystem* fsdevGetDeviceFileSystem(const char*) {return &fs;}
int fsFsOpenDirectory(FsFileSystem*,const char*,int,FsDir*){++opened;return 0;}
void fsDirClose(FsDir*){--opened;}
int fsDirRead(FsDir* d,s64* count,unsigned size,FsDirectoryEntry* out) {
    *count=0;
    while(d->at<names.size() && *count<size) {
        const auto& name=names[d->at++];
        out[(*count)++]={name.c_str(),s64(std::filesystem::file_size(name))};
    }
    return 0;
}
int fsFsOpenFile(FsFileSystem*,const char* path,int,FsFile* f) {
    *f=fopen(path,"rb");
    if(*f) ++opened;
    return !*f;
}
void fsFileClose(FsFile* f){--opened;fclose(*f);}
int fsFileRead(FsFile* f,u64 at,void* p,size_t size,int,u64* got) {
    ++reads;
    if(fseek(*f,at,SEEK_SET)) return 1;
    *got=fread(p,1,size,*f);
    return ferror(*f);
}
#include "recording_files.hpp"
#include "last_recording.hpp"
int main(int argc,char** argv) {
    assert(argc==4);
    const std::string start="2026-12-31T04:21:00+08:00";
    assert(recordingRange(start,"2026-12-31T12:59:30+08:00")=="2026-12-31 04:21～12:59");
    assert(recordingRange(start,"2027-01-01T00:01:10+08:00")=="2026-12-31 04:21～2027-01-01 00:01");
    assert(recordingRange("",start)=="—～2026-12-31 04:21");
    assert(recordingRange(start,"")=="2026-12-31 04:21～—");
    assert(recordingRange("","")=="—");
    const bool split=std::string(argv[2])=="split",silent=std::string(argv[2])=="silent";
    const std::string ext=argv[1];
    LastRecording card;
    assert(!card.update() && !card.hint() && !card.toggle() && !opened);
    names={"0."+ext};
    if(split) names.insert(names.begin(),"1."+ext);
    u64 bytes=0;
    for(auto& f:names) bytes+=std::filesystem::file_size(f);
    card.reset();
    assert(!card.update() && card.hint() && !opened && reads==1);
    for(int i=0;i<180;i++) assert(!card.update() && reads==1);
    assert(card.toggle() && !card.hint() && card.viewing() && !card.ready());
    // Return from the reading state without waiting for a scan, then reopen.
    assert(card.toggle() && card.hint() && !card.viewing() && reads==1);
    assert(card.toggle() && card.viewing() && !card.hint());
    assert(!card.update());
    const auto partialReads=reads;
    assert(card.toggle() && !opened && !card.viewing() && card.hint() && reads==partialReads);
    assert(card.toggle() && card.viewing());
    for(int i=0;i<1000 && !card.ready();i++) assert(!card.update());
    assert(card.ready() && !opened && card.length==argv[3] && card.size==std::to_string(bytes));
    assert(card.format==std::string(ext=="mkv"?"MKV":"MP4")+(silent?" · No audio":" · PCM"));
    assert(card.range=="2026-12-18 23:59～12-19 01:00");
    assert(card.video==(silent?"1080p · 24.00 FPS":"720p · 40.00 FPS"));
    auto after=reads;
    assert(card.toggle() && card.hint() && !card.viewing());
    assert(card.toggle() && !card.update() && card.ready() && reads==after);
    // A new start or history change cancels any in-flight lookup.
    card.reset();
    assert(card.toggle());
    card.update();
    card.reset();
    assert(!opened && !card.viewing() && !card.hint());
    names.clear();
    assert(!card.update() && !card.toggle() && !card.hint() && !opened);
    printf("Last recording: %s %s, bidirectional X, early return, metadata, midnight, caching and invalidation OK\n",argv[1],argv[2]);
}
