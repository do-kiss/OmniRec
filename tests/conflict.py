"""Exercise the launcher's boot and service checks with a fake SD and SM."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
launcher=(root/'sysmodules/omnirec-launch/source/launcher.c').read_text()
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'conflict.cpp'
    f.write_text('''
#include <cassert>
#include <cstdio>
#include <string>
#include <set>
using u8=unsigned char;
using SmServiceName=std::string;
using FsFileSystem=std::set<std::string>;
using FsDirEntryType=int;
bool tap=false,vi=false;
#define R_SUCCEEDED(rc) ((rc)==0)
#define R_FAILED(rc) ((rc)!=0)
#define smEncodeName(x) x
#define tipcDispatchInOut(sm,cmd,name,value) fakeSm(cmd,name,value)
int fakeSm(int cmd,const std::string& name,u8& out){
    assert((cmd==65100 && name=="sftap") || (cmd==65004 && name=="vi:u"));
    out=cmd==65100?tap:vi;
    return 0;
}
int fsFsGetEntryType(FsFileSystem *fs,const char *path,int*){return !fs->count(path);}
#include "capture_owner.h"
'''+launcher[launcher.index('static bool FrameTapBoot'):launcher.index('void Launcher(bool warm)')]+'''
int main(){
    assert(captureOwner(false)==CaptureFree);
    assert(captureOwner(true)==CaptureFrameTap);
    vi=true;
    assert(captureOwner(false)==CaptureOther);
    tap=true;
    assert(captureOwner(false)==CaptureFrameTap);
    for(auto id:{"0100000000000C20","0100000000000C21"}){
        FsFileSystem sd;
        std::string dir=std::string("/atmosphere/contents/")+id;
        assert(!FrameTapBoot(&sd));
        sd.insert(dir+"/exefs.nsp");
        assert(!FrameTapBoot(&sd));
        sd.insert(dir+"/flags/boot2.flag");
        assert(FrameTapBoot(&sd));
        sd.erase(dir+"/exefs.nsp");
        assert(!FrameTapBoot(&sd));
    }
}
''')
    subprocess.run(['c++','-std=c++20','-iquote',root/'common',f,'-o',f.with_suffix('')],check=True)
    subprocess.run([f.with_suffix('')],check=True)
print('Frame Tap boot entries, disabled installs, stale flags, process and service conflicts OK')
