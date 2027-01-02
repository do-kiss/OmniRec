#include "media_details.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
using namespace omnirec;
struct File {
    FILE* file;
    uint64_t bytes,readBytes=0;
    bool read(uint64_t at,uint8_t* data,size_t n) {
        readBytes+=n;
        return at+n<=bytes && !fseek(file,at,SEEK_SET) && fread(data,1,n,file)==n;
    }
};
int main(int argc,char** argv) {
    media::Reader parser;
    media::Summary total;
    for(int i=1;i<argc;i++) {
        auto f=fopen(argv[i],"rb");
        assert(f && !fseek(f,0,SEEK_END));
        File file{f,uint64_t(ftell(f))};
        unsigned char header[1536];
        assert(file.read(0,header,sizeof header));
        history::Catalog catalog;
        catalog.add("renamed",file.bytes,header,sizeof header);
        catalog.finish();
        assert(catalog.entries.size()==1);
        auto part=catalog.entries[0].parts.front();
        parser.reset();
        auto bad=part; ++bad.number;
        assert(!parser.step(file,bad));
        parser.reset();
        file.readBytes=0;
        unsigned steps=0;
        while(!parser.done()) {
            assert(++steps<10000000);
            if(!parser.step(file,part)){ fprintf(stderr,"failed %s step %u\n",argv[i],steps);return 1; }
        }
        const auto& s=parser.info;
        if(s.audioBytes) assert(s.hz==48000 && s.bits==16 && s.channels==2);
        total.add(s,parser.isMp4);
        printf("%u %u %u %u %u %u %llu %u %llu\n",s.width,s.height,s.profile,s.frames,
            s.videoBytes,s.audioBytes,(unsigned long long)s.videoUs,s.target,(unsigned long long)file.readBytes);
        fclose(f);
    }
    media::Summary mix;
    mix.add({30,1000000,0,1000000,1280,720,100,30},false);
    mix.add({180,2000000,576000,3000000,1920,1080,100,60},false);
    assert(mix.fps()==52.5 && mix.mbps()==6 && mix.mixedResolution && mix.mixedTarget);
    assert(mix.audioParts==1 && !mix.mixedProfile && !mix.mixedFormat);
}
