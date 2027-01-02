struct Service {};
namespace bootTest {
using namespace ams::mitm::applet;
using namespace ams;
struct FsFileSystem {};
struct FsFile {std::string path;};
using s64=int64_t;
constexpr int FsOpenMode_Read=1,FsReadOption_None=0;
#define R_SUCCEEDED(rc) ((rc)==0)
#define MAKERESULT(m,d) ((m)|((d)<<9))
int fsFsOpenFile(FsFileSystem*,const char *path,int,FsFile* f) {
    f->path=std::string("sdmc:")+path;
    return files.count(f->path)?0:MAKERESULT(2,1);
}
int fsFileGetSize(FsFile* f,s64* n){*n=files.at(f->path).size();return 0;}
int fsFileRead(FsFile* f,int,void* p,u64 n,int,u64* got){
    *got=FS::read(f->path.c_str(),p,n);return 0;
}
void fsFileClose(FsFile*){}
void serviceClose(Service*){}
int smGetService(Service*,const char*){return 0;}
int serviceDispatchInOut(Service*,int cmd,u64,u32& result){
    assert(cmd==34);result=MappingInactive;return 0;
}
#include "boot_actual.hpp"
void checkLite() {
    FsFileSystem sd;
    mappingReady=false;
    char ini[omnirec::ini::ConfigBytes];
    assert(omnirec::ini::encode(omnirec::ini::DefaultConfig,ini,sizeof ini));
    files[omnirec::ini::file]=ini;
    PrepareBootMapping(&sd);
    files.erase(omnirec::ini::file);
    assert(bootHid && CheckCaptureMapping(3)==MappingCaptureOnly);
    dev[3].map.other=7;
    assert(CheckCaptureMapping(3)==MappingOther);
    dev[3].map.other=9;
    assert(ConnectMappingService() && !bootHid);
}
void check() {
    FsFileSystem sd;
    const auto records=files;
    const auto sessions=sys;
    omnirec::ini::Config config{};
    char ini[omnirec::ini::ConfigBytes];
    auto prepare=[&] {
        assert(omnirec::ini::encode(config,ini,sizeof ini));
        files[omnirec::ini::file]=ini;
        PrepareBootMapping(&sd);
    };
    for(auto& b:config.recording.bindings.action) b.trigger=omnirec::shortcut::Off;
    prepare();
    assert(!bootHid && preloadResult==MappingInactive);
    config.recording.bindings.action[1]={omnirec::Capture,omnirec::shortcut::Tap,3,2};
    files.begin()->second.pop_back();
    prepare();
    assert(!bootHid && preloadResult==MappingReadError);
    files=records;
    files.begin()->second.back()^=1;
    prepare();
    assert(!bootHid && preloadResult==MappingReadError);
    files=records;
    prepare();
    assert(bootHid && sys==sessions+1);
    files.clear(); // The first 1271 must not depend on an SD read.
    assert(CheckCaptureMapping(2)==MappingCaptureOnly);
    assert(CheckCaptureMapping(0)==MappingUnowned);
    assert(CheckCaptureMapping(3)==MappingUnowned);
    dev[2].map.other=1;
    assert(CheckCaptureMapping(2)==MappingOther);
    dev[2].map.other=9;
    assert(ConnectMappingService());
    assert(!bootHid && sys==sessions && CheckCaptureMapping(2)==MappingInactive);
    files=records;
}
}
