"""Exercise the actual history scan, writer transitions and deletion on disposable files."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'overlay/source'
main=(src/'main.cpp').read_text()
ui=(src/'history_ui.hpp').read_text()
files=(src/'recording_files.hpp').read_text().split('// Shared incremental')[0].replace('#pragma once','')
scan=main[main.index('static bool loadCatalog('):main.index('static bool readWriter(')]
gate=main[main.index('constexpr u64 Core='):main.index('static bool sendSettings(')]
fields=ui[ui.index('    using Hold='):ui.index('    static u64 ms()')]
reload_view=ui[ui.index('    void clamp()'):ui.index('    void alert(')]
refresh=ui[ui.index('        const bool canRefresh='):ui.index('        if(hold.phase!=Hold::Idle || (showNames')]
confirm=ui[ui.index('    void prepareFlight()'):ui.index('    struct Body')]
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)
    test=path/'offline.cpp'
    test.write_text(r'''
#include "heap_buffer.hpp"
#include <array>
static int failAt=0;
namespace omnirec {
template<class T> auto checkedBuffer(size_t n) {
    return tryBuffer<T>(failAt && !--failAt?0:n);
}
}
#define tryBuffer checkedBuffer
#include "history_delete.hpp"
#include <cassert>
#include <utility>
#include <fstream>
#include <filesystem>
namespace hist=omnirec::history;
namespace fs=std::filesystem;
using u64=uint64_t;
using Timeline=hist::Timeline;
#include "features.hpp"
unsigned char writer=1;
#define R_VALUE(x) (x)
#define MAKERESULT(m,d) ((m)|((d)<<9))
#define R_FAILED(x) ((x)!=0)
int pm=MAKERESULT(15,1),calls=0;
bool online=false,active=false,busy=false;
int pmdmntGetProcessId(u64*,u64){return pm;}
bool query(omnirec::Info& i){++calls;i.active=active;i.busy=busy;i.recordingId[0]=writer;return online;}
bool connectServer(){++calls;return online;}
const char* tr(const char* s){return s;}
int* fsdevGetDeviceFileSystem(const char*){return &pm;}

#define R_SUCCEEDED(x) ((x)==0)
using s64=int64_t;
using FsFileSystem=int;
constexpr auto recordDir=".";
constexpr int FS_MAX_PATH=0x301,FsDirOpenMode_ReadFiles=0,FsOpenMode_Read=0,FsReadOption_None=0;
struct FsDir { fs::directory_iterator it; };
struct FsDirectoryEntry { char name[FS_MAX_PATH];s64 file_size; };
struct FsFile { unsigned id,part; };
int dirs=0,handles=0,scans=0;
int currentResult=MAKERESULT(2,7);
bool readError=false;
int fsFsOpenDirectory(int*,const char*,int,FsDir* dir) {
    ++scans;++dirs;dir->it=fs::directory_iterator(".");return 0;
}
void fsDirClose(FsDir*){--dirs;}
int fsDirRead(FsDir* dir,s64* count,s64 n,FsDirectoryEntry* out) {
    if(readError) return 1;
    *count=0;
    while(dir->it!=fs::directory_iterator{} && *count<n) {
        const auto& file=*dir->it;
        if(file.path().extension()==".mkv") {
            auto& entry=out[(*count)++];
            std::strcpy(entry.name,file.path().filename().c_str());
            entry.file_size=2048+file.file_size();
        }
        ++dir->it;
    }
    return 0;
}
int fsFsOpenFile(int*,const char* path,int,FsFile* f) {
    const auto name=fs::path(path).filename().string();
    if(name=="current.mkv" && currentResult) return currentResult;
    if(name=="locked.mkv") return MAKERESULT(2,7);
    f->id=name[0]=='b'?2:name=="c.mkv"?3:1;
    f->part=name.starts_with("part")?name[4]-'0':1;
    ++handles;return 0;
}
void fsFileClose(FsFile*){--handles;}
int fsFileRead(FsFile* f,u64,unsigned char* p,size_t n,int,u64* got) {
    std::memset(p,0,n);
    p[3]=32;std::memcpy(p+4,"ftypisom",8);
    std::memcpy(p+32,"\0\0\0\166uuid",8);
    std::memcpy(p+40,"OmniRec-MP4-v001",16);
    std::memset(p+56,'0',32);p[57]+=(unsigned char)f->id;p[91]=f->part;
    std::memcpy(p+154,"mdat",4);
    *got=n;return 0;
}
int fsFsDeleteFile(int*,const char* path){
    assert(!dirs && !handles);
    return std::remove(path);
}
unsigned showCount=0;
u64 now=1000;
u64 ms(){return now;}
struct DurationScan {void release(){}};
''' +files+scan+gate+'''
struct History {
'''+fields+reload_view+'''
    void poll(){
'''+refresh+'''
    }
    auto flying() const {return std::vector<size_t>(flights.begin(),flights.begin()+flightCount);}
    bool error=false;
    std::string message;
    void alert(const char* s,bool e=true){error=e;message=s;}
'''+confirm+'''
};
void testLiveHistory(){
    pm=0; online=active=busy=true;
    History page;
    auto empty=[&]{
        assert(page.readable && !page.catalog.incomplete && !page.retry.due);
        assert(page.catalog.entries.empty() && !page.catalog.bytes);
    };
    page.reload(); empty(); // waiting for the first frame
    std::ofstream("current.mkv")<<"live";
    page.reload(); empty(); // only the open part
    auto before=scans;
    for(int i=0;i<20;i++){now+=750;page.poll();empty();}
    assert(scans==before);
    std::ofstream("part2.mkv")<<"closed";
    page.reload(); empty(); // closed part of the same recording
    std::ofstream("b.mkv")<<"earlier";
    page.reload();
    assert(page.catalog.entries.size()==1 && page.catalog.entries[0].firstName()=="b.mkv");
    assert(page.catalog.bytes==2055 && !page.retry.due);
    fs::remove("b.mkv");
    std::ofstream("locked.mkv")<<"unrelated";
    page.reload();assert(page.catalog.incomplete && page.retry.due);
    fs::remove("locked.mkv");
    currentResult=MAKERESULT(2,39);
    page.reload();assert(page.catalog.incomplete && page.retry.due);
    readError=true;
    page.reload();assert(!page.readable && page.retry.due);
    readError=false;currentResult=0;
    page.reload();empty(); // the active file may also be readable
    active=busy=false;
    now+=750;page.poll();
    assert(page.catalog.entries.size()==1 && page.catalog.entries[0].parts.size()==2);
    assert(page.catalog.bytes==4106 && !page.retry.due);
    currentResult=MAKERESULT(2,7);
    fs::remove("part2.mkv");
    page.reload();assert(page.catalog.incomplete && page.retry.due);
    fs::remove("current.mkv");
    assert(!dirs && !handles);
    online=false;pm=MAKERESULT(15,1);calls=0;
}
int main(){
    testLiveHistory();
    History h;
    std::ofstream("part1.mkv")<<"first";
    std::ofstream("part2.mkv")<<"last";
    h.reload();
    auto blocked=[&]{
        h.error=false;h.confirm();
        assert(h.error && fs::exists("part1.mkv") && fs::exists("part2.mkv"));
    };
    for(int failure:{1,2}) {
        failAt=failure;
        h.hold.begin(ms());blocked();
        assert(h.message=="Low memory · Not deleted" && h.hold.phase==hist::DeleteHold::Returning);
        assert(!dirs && !handles && !failAt);
    }
    readError=true;blocked();readError=false;
    assert(h.message=="SD read error · Not deleted" && !dirs && !handles);
    std::ofstream("part3.mkv")<<"new";
    blocked();
    assert(fs::exists("part3.mkv"));
    fs::remove("part3.mkv");
    blocked();
    std::ofstream("copy.mkv")<<"first";
    blocked();
    assert(fs::exists("copy.mkv") && h.catalog.entries.size()==3);
    h.confirm();
    assert(!fs::exists("copy.mkv") && fs::exists("part1.mkv") && fs::exists("part2.mkv"));
    assert(h.catalog.entries.size()==1);
    pm=0;blocked();
    online=true;active=true;busy=true;blocked();
    writer=0;blocked();
    writer=1;
    hist::Recording duplicate=h.catalog.entries.front();
    duplicate.key+="/copy";
    assert(deletionBlock(duplicate));
    active=false;busy=true;blocked();
    busy=false;pm=MAKERESULT(15,1);online=false;calls=0;
    std::ofstream("part2.mkv")<<"changed";
    blocked();
    h.error=false;h.confirm();
    assert(!calls && !h.error && !fs::exists("part1.mkv") && !fs::exists("part2.mkv"));
    assert(h.catalog.entries.empty() && h.hold.phase==hist::DeleteHold::Dissolving);
    std::ofstream("part1.mkv")<<"single";
    h.reload();
    pm=0;online=true;
    h.confirm();
    assert(!fs::exists("part1.mkv") && !h.error);
    std::ofstream("part1.mkv")<<"old part 1";
    std::ofstream("part2.mkv")<<"old part 2";
    std::ofstream current("current.mkv");
    current<<"writing...";
    h.reload();
    active=busy=true;
    writer=2;
    h.confirm();
    assert(!h.error && !fs::exists("part1.mkv") && !fs::exists("part2.mkv"));
    current<<"still writing";
    current.close();
    assert(fs::file_size("current.mkv")==23);
    std::ofstream("part1.mkv")<<"a";
    std::ofstream("part2.mkv")<<"a";
    std::ofstream("b.mkv")<<"b";
    std::ofstream("c.mkv")<<"c";
    active=busy=false;
    h.reload();
    h.selected=1;
    auto& rows=h.catalog.entries;
    auto& m=h.marks;
    m.paint(0,rows,true); m.paint(1,rows,false); m.paint(0,rows,false);
    assert(m.count==2 && m.files==3);
    m.paint(1,rows,true); m.paint(0,rows,false);
    assert(!m.count && !m.files);
    m.toggleAll({});
    assert(!m.all(0));
    m.paint(1,rows,true);
    m.toggleAll(rows);
    assert(m.all(3) && m.files==4);
    m.toggleAll(rows);
    assert(!m.count && !m.files && !m.marked(1));
    auto select=[&]{
        m.paint(0,rows,true); m.paint(2,rows,true);
        h.prepareFlight();
        assert(h.flying()==std::vector<size_t>({0,2}) && m.files==3);
    };
    select();
    writer=3;active=busy=true;
    blocked();
    assert(fs::exists("c.mkv"));
    active=busy=false;
    std::ofstream("c.mkv")<<"changed";
    blocked();
    select();
    h.error=false;h.confirm();
    assert(!h.error && !m.count && rows.size()==1 && h.catalog.bytes==2049);
    assert(!fs::exists("part1.mkv") && !fs::exists("part2.mkv") && !fs::exists("c.mkv"));
    assert(fs::exists("b.mkv") && h.selected==0 && rows[0].slide==Timeline::Row);
    rows.resize(1000);
    h.timeline.build(rows);
    h.timeline.scroll=500*Timeline::Row;
    m.toggleAll(rows);
    h.prepareFlight();
    assert(h.flying()==std::vector<size_t>({499,500,501,502,503,504,505}));
    assert(m.all(1000));
    for(int scroll=0;scroll<Timeline::Row;++scroll) {
        h.timeline.scroll=500*Timeline::Row+scroll;
        h.prepareFlight();
        const auto first=h.timeline.first();
        size_t last=first;
        while(h.timeline.y(last)<Timeline::Height) ++last;
        assert(h.flightCount==last-first+2 && h.flights[0]==first-1 && h.flying().back()==last);
    }
    h.timeline.scroll=500*Timeline::Row;
    m.paint(499,rows,true); m.paint(505,rows,true);
    h.prepareFlight();
    assert(h.flights.front()==498 && h.flying().back()==506 && m.count==998 && !m.all(1000));

}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',src,'-I',root/'sysmodules/sys-omnirec/source',test,'-o',path/'offline'],check=True)
    subprocess.run([path/'offline'],cwd=temp,check=True)
print('Live-only empty history, split exclusion, saved rows, save refresh, unrelated locks and directory errors OK')
print('Low memory, new/removed parts, copies, flight capacity, active writer protection, deletion during capture, offline split deletion, idle single deletion, busy, unknown state and changed files OK')
