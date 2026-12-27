"""Exercise History::confirm on disposable files, with simulated PM and recorder states."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
src=root/'overlay/source'
main=(src/'main.cpp').read_text()
ui=(src/'history_ui.hpp').read_text()
gate=main[main.index('constexpr u64 Core='):main.index('#include "history_ui.hpp"')]
confirm=ui[ui.index('    void confirm()'):ui.index('    struct Body')]
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp)
    test=path/'offline.cpp'
    test.write_text(r'''
#include "history.hpp"
#include <cassert>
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
const auto& recordPath(const std::string& name){return name;}
int fsFsDeleteFile(int*,const char* path){return std::remove(path);}
u64 ms(){return 1000;}
bool loadCatalog(hist::Catalog& out) {
    for(auto name:{"part1.mkv","part2.mkv"}) if(fs::exists(name))
        out.files.push_back({name,fs::file_size(name),unsigned(name[4]-'0'),"01000000000000000000000000000000","",""});
    out.finish();
    return true;
}
'''+gate+'''
struct History {
    int selected=0,erased=0,collapsed=0,scrollBack=0,scrollStart=0;
    static constexpr int Row=Timeline::Row,Band=Timeline::Band;
    Timeline timeline;
    hist::Catalog catalog;
    hist::DeleteHold hold;
    struct Scan { void reset(){} } scan;
    bool error=false;
    void alert(const char*,bool e=true){error=e;}
    void clamp(){}
    void reload(){catalog={};loadCatalog(catalog);timeline.build(catalog.entries);}
'''+confirm+'''
};
int main(){
    History h;
    std::ofstream("part1.mkv")<<"first";
    std::ofstream("part2.mkv")<<"last";
    h.reload();
    auto blocked=[&]{
        h.error=false;h.confirm();
        assert(h.error && fs::exists("part1.mkv") && fs::exists("part2.mkv"));
    };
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
}
''')
    subprocess.run(['c++','-std=c++20','-I',root/'common','-I',src,'-I',root/'sysmodules/sys-omnirec/source',test,'-o',path/'offline'],check=True)
    subprocess.run([path/'offline'],cwd=temp,check=True)
print('Active writer protection, deletion during capture, offline split deletion, idle single deletion, busy, unknown state and changed files OK')
