#include <utility>
#include <cstdio>
#include <cstdint>
#include <cassert>
#include "timestamps.hpp"
#include "history.hpp"
#include "mp4_sink.hpp"
struct Sink : IndexSink {
    bool mp4=false;
    omnirec::dates::Stamp startTime{};
    omnirec::dates::Stamp clockNow() {
        omnirec::dates::Stamp result{};
        result.set(1797613200+count,2026,12,19,1,0,count,28800);
        return result;
    }
    bool patchEnd(uint64_t at,const unsigned char *p,size_t n) {
        assert(at+n<1536 && at+n<=uint64_t(ftell(file)));
        return !fseek(file,at,SEEK_SET) && fwrite(p,1,n,file)==n && !fseek(file,0,SEEK_END);
    }
    unsigned count{};
    bool full{};
    void status(const char *) {}
    bool open() {
        full=false; // A new split file starts at byte zero.
        startTime.set(1797609598+count,2026,12,18,23,59,58+count,28800);
        char name[64];
        snprintf(name,sizeof name,mp4?"%u.mp4":"%u.mkv",count++);
        file=fopen(name,"w+b");
        return file;
    }
    bool close() { return fclose(file)==0; }
    bool append(const void *data,size_t n) { return fwrite(data,1,n,file)==n; }
    uint64_t position() { return std::exchange(full,false) ? 3ULL*1024*1024*1024 : ftell(file); }
};
#include "recorder.hpp"
int main(int argc,char **argv) {
    bool split=argc>1 && !strcmp(argv[1],"split");
    bool full=argc>1 && !strcmp(argv[1],"1080");
    const uint32_t w=full?1920:1280,h=full?1080:720;
    nxrec::Recorder r;
    r.mp4=r.sink.mp4=argc>2;
    r.recordingId[0]=0xab;
    r.soundEnabled=!full;
    r.rate=full?30:60;
    const uint32_t magic=0x52544653;
    uint8_t bytes[0x220000];
    uint64_t us=0;
    auto packet=[&](nxrec::Header h) {
        assert(r.receive(reinterpret_cast<uint8_t *>(&h),sizeof h,us));
        assert(r.receive(bytes,h.length,us));
    };
    packet({magic,2,24,0,0,0,32,0,0});
    for(unsigned scene=0;scene<3;++scene) {
        for(unsigned i=0;i<120;++i) {
            us+=full?33333:16667;
            uint32_t n;
            assert(fread(&n,4,1,stdin)==1 && n<=sizeof bytes);
            assert(fread(bytes,1,n,stdin)==n);
            if(scene==1 && i==0 && !split) {
                // A predictive frame from a new encoder must be discarded.
                nxrec::Unit unit;
                assert(nxrec::parse(bytes,n,unit) && unit.key);
                auto *type=const_cast<uint8_t *>(unit.slice.data);
                auto saved=*type;
                *type=0x41;
                packet({magic,2,2,w,h,0,n,0,0});
                assert(r.waiting && r.opened && r.sink.count==1);
                *type=saved;
            }
            r.sink.full=split && scene==1 && i==0;
            packet({magic,2,2,w,h,0,n,0,i});
            assert(!r.waiting);
            if(i && scene!=1 && !full) {
                memset(bytes,0,3200);
                packet({magic,2,8,48000,2,0,3200,0,i});
            }
        }
        if(scene==1) {
            us+=3000000;
            r.checkGap(us);
            assert(r.waiting && r.opened);
        }
    }
    if(argc>1 && !strcmp(argv[1],"interrupt")) {
        assert(r.sink.close()); // Complete clusters only, no finalization.
        return 0;
    }
    assert(r.close() && r.sink.count==(split?2:1));
    assert(r.metrics.frames==360 && r.metrics.gapCount==1);
    assert(r.metrics.maxGapUs==3000000u+(full?33333u:16667u));
    uint64_t total=0;
    for(unsigned i=0;i<r.sink.count;i++) {
        char path[64]; snprintf(path,sizeof path,r.mp4?"%u.mp4":"%u.mkv",i);
        auto fp=fopen(path,"rb"); assert(fp);
        assert(fread(bytes,1,1536,fp)==1536);
        fclose(fp);
        omnirec::dates::Metadata m{};
        assert(omnirec::dates::inspect(bytes,1536,m) && m.part==i+1);
        assert(!strncmp(m.id,"ab00",4) && m.start[0] && m.end[0]);
        assert(m.durationMs>0);
        total+=m.durationMs;
        if(r.mp4) {
            using namespace omnirec::dates;
            Metadata prior{};
            assert(!inspect(bytes,Mp4BrandSize+137,prior));
            assert(inspect(bytes,Mp4BrandSize+138,prior));
            // Header layout of a previously recorded iso6 part.
            unsigned char legacy[166]={};
            memcpy(legacy,"\0\0\0\034ftypiso6\0\0\0\1iso6isommp41",28);
            memcpy(legacy+28,bytes+Mp4BrandSize,138);
            assert(inspect(legacy,sizeof legacy,prior));
            assert(prior.part==m.part && prior.durationMs==m.durationMs);
            assert(!strcmp(prior.id,m.id) && !strcmp(prior.start,m.start) && !strcmp(prior.end,m.end));
        }
        bytes[r.mp4?omnirec::dates::Mp4BrandSize+8:0]^=1;
        assert(!omnirec::dates::inspect(bytes,1536,m));
    }
    assert(total==r.totalMediaMs && r.ended.posix==1797613200+r.sink.count);
    nxrec::Unit u;
    const uint8_t broken[]={0,0,1,0x67,0,0,1,0x65};
    assert(!nxrec::parse(broken,sizeof broken,u));
}
