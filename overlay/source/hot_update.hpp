#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "omni_version.h"

namespace omnirec::update {
constexpr uint32_t version(const char* s) {
    uint32_t result=0;
    for(int i=0;i<3;i++) {
        unsigned n=0;
        if(*s<'0' || *s>'9') return 0;
        while(*s>='0' && *s<='9') {
            n=n*10+unsigned(*s++-'0');
            if(n>255) return 0;
        }
        result=(result<<8)|n;
        if(i<2 && *s++!='.') return 0;
    }
    return *s?0:result;
}
constexpr auto target=version(OMNI_VERSION);
static_assert(target!=0);
inline bool supportsReload(const char* live) {
    // 0.9.23 introduced the menu's VI bypass. These builds share the
    // 128-byte snapshot and the busy-aware background switch (25).
    const auto v=version(live);
    return v>=version("0.9.23") && v<target && v>>8==target>>8;
}

// Validate the three packages produced by tools/package.py before taking a working
// recorder offline. toolbox.json is a display label, not a runtime handshake.
inline bool matches(const char* path,uint64_t tid) {
    FILE* file=fopen(path,"rb");
    if(!file) return false;
    static unsigned char header[4096];
    const size_t n=fread(header,1,sizeof header,file);
    const long length=fseek(file,0,SEEK_END)==0?ftell(file):-1;
    fclose(file);
    if(n!=sizeof header || length<0) return false;
    auto word=[](size_t pos){uint32_t v; memcpy(&v,header+pos,4); return v;};
    auto wide=[](size_t pos){uint64_t v; memcpy(&v,header+pos,8); return v;};
    if(memcmp(header,"PFS0",4) || word(4)!=2 || word(8)!=32 ||
       wide(16)!=0 || word(32)!=0 || word(56)!=10 ||
       memcmp(header+64,"main.npdm\0main",15)) return false;
    constexpr size_t meta=96;
    const auto size=wide(24);
    if(size<128 || size>n-meta-4 || wide(40)!=size ||
       wide(48)!=uint64_t(length)-meta-size || memcmp(header+meta+size,"NSO0",4)) return false;
    const auto aci=word(meta+0x70);
    return !memcmp(header+meta,"META",4) && word(meta+0x18)==target && aci<=size-24 &&
           !memcmp(header+meta+aci,"ACI0",4) && wide(meta+aci+16)==tid;
}
inline bool installed() {
    for(uint64_t tid=0x420000000524543aULL;tid<=0x420000000524543cULL;tid++) {
        char path[96];
        snprintf(path,sizeof path,"sdmc:/atmosphere/contents/%016llX/exefs.nsp",(unsigned long long)tid);
        if(!matches(path,tid)) return false;
    }
    return true;
}
}
