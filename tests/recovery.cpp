#include "recovery.hpp"
#include "mp4_sink.hpp"
#include <cassert>
#include <memory>
using namespace omnirec;
struct Disk : IndexSink {
    FILE* src{};
    uint8_t buffer[65536];
    dates::Stamp startTime{};
    uint64_t position(){return ftell(file);}
    bool read(uint64_t at,uint8_t *p,size_t n) {
        return !fseek(src,at,SEEK_SET) && fread(p,1,n,src)==n;
    }
    bool space(uint64_t){return true;}
    bool append(const void* p,size_t n){return fwrite(p,1,n,file)==n;}
    bool patchEnd(uint64_t at,const uint8_t *p,size_t n) {
        auto save=position();
        return indexWrite(at,p,n) && !fseek(file,save,SEEK_SET);
    }
};
int main(int argc,char** argv) {
    assert(argc==2);
    Disk f;
    f.src=fopen(argv[1],"rb");
    assert(f.src && !fseek(f.src,0,SEEK_END));
    auto size=ftell(f.src);
    auto first=std::min<long>(1536,size);
    assert(f.read(0,f.buffer,first));
    history::Catalog h;
    h.add("input",size,f.buffer,first);
    if(h.files.empty() || !h.files.front().interrupted) return 1;
    recovery::Job job;
    if(!job.begin(f,h.files.front())) return 1;
    f.file=fopen("copy","w+b");
    assert(f.file);
    uint8_t id[16]={0x89};
    char hex[32]; dates::idHex(hex,id);
    auto result=recovery::Result::Working;
    unsigned loops=0;
    while(result==recovery::Result::Working) {
        assert(++loops<50000);
        result=job.step(f,hex);
    }
    if(result!=recovery::Result::Saved) return 1;
    assert(!fflush(f.file) && !fseek(f.file,0,SEEK_END));
    auto bytes=ftell(f.file);
    fclose(f.src); f.src=f.file;
    assert(f.read(0,f.buffer,std::min<long>(1536,bytes)));
    history::Catalog copy;
    copy.add("copy",bytes,f.buffer,std::min<long>(1536,bytes));
    assert(copy.files.size()==1);
    auto& part=copy.files.front();
    assert(!part.interrupted && part.durationMs && part.group!=h.files.front().group && part.ended.empty());
    media::Reader reader;
    assert(reader.step(f,part) && reader.done() && reader.info.frames && reader.info.width==320);
    fclose(f.file);
}
