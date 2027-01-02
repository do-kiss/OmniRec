#pragma once
#include <cstdio>
#include <cstdint>
// Use a small scratch area so the tests exercise multi-batch index writes.
struct IndexSink {
    FILE *file{};
    uint8_t buffer[8192]{};
    bool beginIndex(uint64_t) { return fflush(file)==0; }
    bool indexRead(uint64_t at,uint8_t *p,size_t n) {
        return !fseek(file,at,SEEK_SET) && fread(p,1,n,file)==n;
    }
    bool indexWrite(uint64_t at,const uint8_t *p,size_t n) {
        return !fseek(file,at,SEEK_SET) && fwrite(p,1,n,file)==n;
    }
};
