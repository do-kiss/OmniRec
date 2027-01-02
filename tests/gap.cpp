#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "timestamps.hpp"
#include "mp4_sink.hpp"
struct Sink : IndexSink {
    omnirec::dates::Stamp startTime{};
    omnirec::dates::Stamp clockNow() { return {}; }
    bool mp4{};
    bool patchEnd(uint64_t at,const unsigned char *p,size_t n) {
        return !fseek(file,at,SEEK_SET) && fwrite(p,1,n,file)==n;
    }
    bool open(){file=fopen(mp4?"gap.mp4":"gap.mkv","w+b");return file;}
    bool append(const void *p,size_t size){return fwrite(p,1,size,file)==size;}
    bool close(){return fclose(file)==0;}
    uint64_t position(){return ftell(file);}
    void status(const char*){}
};
#include "recorder.hpp"
int main(int argc,char**) {
    nxrec::Recorder r;
    r.mp4=r.sink.mp4=argc>1;
    static uint8_t buf[0x220000];
    for(unsigned i=0;i<360;i++) {
        using Metric=nxrec::Recorder::Metrics;
        r.metrics.scene=i<=120?Metric::Home:i<=240?Metric::Album:Metric::Game;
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
    assert(r.metrics.frames==360 && !r.metrics.gapCount);
    assert(r.metrics.audioFrames==288000 && r.metrics.endDeltaMs()==0);
    auto &m=r.metrics;
    assert(m.received[0]==96000 && !m.received[1] && m.received[2]==95200);
    assert(m.padding[1]>90000 && m.padding[1]+m.padding[2]==m.padded && !m.padding[3]);
    assert(!m.zeroFrames[2] && !m.zeroFrames[1]);
    uint8_t zero[401]{};
    m.input(zero+1,400);m.input(zero,400);
    assert(m.longestZero[2]==200);
    m.pad(48,m.lastFrameUs+250000);
    m.input(zero,400);
    assert(m.padding[3]==48 && m.zeroFrames[2]==300 && m.longestZero[2]==200);
    assert(r.metrics.padded>=96000 && r.metrics.padded<98000);
}
