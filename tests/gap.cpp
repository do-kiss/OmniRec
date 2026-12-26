#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "timestamps.hpp"
struct Sink {
    omnirec::dates::Stamp startTime{};
    omnirec::dates::Stamp clockNow() { return {}; }
    bool mp4{};
    bool patchEnd(uint64_t at,const unsigned char *p,size_t n) {
        return !fseek(f,at,SEEK_SET) && fwrite(p,1,n,f)==n;
    }
    FILE *f{};
    bool open(){f=fopen(mp4?"gap.mp4":"gap.mkv","wb");return f;}
    bool append(const void *p,size_t size){return fwrite(p,1,size,f)==size;}
    bool close(){return fclose(f)==0;}
    uint64_t position(){return ftell(f);}
    void status(const char*){}
};
#include "recorder.hpp"
int main(int argc,char**) {
    nxrec::Recorder r;
    r.mp4=r.sink.mp4=argc>1;
    static uint8_t buf[0x220000];
    for(unsigned i=0;i<360;i++) {
        uint64_t us=10000000+i*1000000ULL/60;
        auto packet=[&](nxrec::Header h) {
            assert(r.receive(reinterpret_cast<uint8_t*>(&h),sizeof h,us));
            assert(r.receive(buf,h.length,us));
        };
        // SFTR sends the preceding interval's audio, then the current picture.
        if(i && (i<=120 || i>240)) {
            memset(buf,i<=120?1:2,3200);
            packet({0x52544653,2,8,48000,2,0,3200,0,i});
        }
        uint32_t len;
        assert(fread(&len,4,1,stdin)==1 && len<=sizeof buf);
        assert(fread(buf,1,len,stdin)==len);
        packet({0x52544653,2,2,1280,720,0,len,0,i});
    }
    assert(r.close());
}
