"""Run the production Storage path using file-backed substitutes for Switch FS/clock."""
from pathlib import Path
import tempfile,subprocess
src=Path("../stratosphere/sys-omnirec/source").resolve()
s=(src/"applet_mitm_net.cpp").read_text()
body=s[s.index("struct Storage {"):s.index("    static omnirec::dates::Stamp clockNow()")]
body+="""
    static omnirec::dates::Stamp clockNow(){
        omnirec::dates::Stamp t{};
        t.set(1797609598,2026,12,18,23,59,58,28800);
        return t;
    }
    u8 buffer[8192]{};
"""
body+=s[s.index("    using Path="):s.index("};\n}\nusing Sink")+3]
stub=r'''
#include "timestamps.hpp"
#include "filenames.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
using u64=uint64_t; using s64=int64_t; using u8=uint8_t;
#define ROOT "."
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
int armGetSystemTick(){return 1;}
namespace fs {
using FileHandle=FILE*; using DirectoryEntryType=int;
constexpr int OpenMode_Write=1, OpenMode_AllowAppend=2;
enum class WriteOption {None};
int GetEntryType(int*,const char*p){return !std::filesystem::exists(p);}
int RenameFile(const char*a,const char*b){return std::filesystem::exists(b)?1:rename(a,b);}
int CreateFile(const char*p,int){FILE*f=fopen(p,"wbx");return f?fclose(f):1;}
int DeleteFile(const char*p){return remove(p);}
int OpenFile(FILE**f,const char*p,int){*f=fopen(p,"r+b");return !*f;}
int WriteFile(FILE*f,s64 at,const void*buf,size_t n,WriteOption){
    return fseek(f,at,SEEK_SET) || fwrite(buf,1,n,f)!=n;
}
int FlushFile(FILE*f){return fflush(f);}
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
        assert((!strncmp(expected,"OmniRec",7)||!strncmp(expected,"OR_",3))==prefixed(rule));
        for(unsigned n=1;n<=count;n++)assert(s.exists(expected,count==1?0:n));
        unsigned files=0;
        for(auto &file:std::filesystem::directory_iterator(".")){assert(file.path().extension()==(mp4?".mp4":".mkv"));assert(file.file_size()==4);++files;}
        assert(files==count);
        std::filesystem::current_path("..");
    }
    puts("144 file-backed storage runs passed, including 1/2/3 parts and midnight.");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp,"storage.cpp").write_text(stub+body+check)
    subprocess.run(["c++","-std=c++20","-I"+str(src),"storage.cpp","-o","check"],cwd=tmp,check=True)
    subprocess.run(["./check"],cwd=tmp,check=True)
