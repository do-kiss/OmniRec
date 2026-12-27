#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Default 720p AVC parameter sets for a mid-game start, from SysDVR
// (exelix11/SysDVR, sysmodule/source/capture.c, GPL-2.0).
static uint8_t sps[256]={0x67,0x64,0x0c,0x20,0xac,0x2b,0x40,0x28,2,0xdd,0x35,1,0xd,1,0xe0,0x80};
static uint8_t pps[256]={0x68,0xee,0x3c,0xb0};
static unsigned ns=16,np=4;

// EBML element sizes use four bytes. Only Segment has unknown length.
typedef struct { uint8_t data[1024]; unsigned n; } Header;
static void put(Header *h,uint64_t value,unsigned bytes) {
    while(bytes) h->data[h->n++]=value>>(8*--bytes);
}
static unsigned begin(Header *h,uint32_t id) {
    put(h,id,id>0xffffff?4:id>65535?3:id>255?2:1);
    put(h,0,4);
    return h->n;
}
static void end(Header *h,unsigned offset,unsigned external) {
    unsigned n=h->n;
    h->n=offset-4;
    put(h,0x10000000u+(n-offset)+external,4);
    h->n=n;
}
static void number(Header *h,unsigned id,unsigned value) {
    unsigned mark=begin(h,id);
    put(h,value,4);
    end(h,mark,0);
}
static void bytes(Header *h,const void *p,size_t n) {
    memcpy(h->data+h->n,p,n);
    h->n+=n;
}
static void string_element(Header *h,unsigned id,const char *s) {
    unsigned mark=begin(h,id);
    bytes(h,s,strlen(s));
    end(h,mark,0);
}
#ifndef MKV_OUTPUT
#define MKV_OUTPUT FILE
#define MKV_APPEND(f,p,n) (fwrite((p),1,(n),(f))==(n))
#endif
static bool mkv_start_ex(MKV_OUTPUT *file,unsigned width,unsigned height,unsigned fps) {
    Header buf={0}, *h=&buf;
    unsigned top=begin(h,0x1a45dfa3);
    string_element(h,0x4282,"matroska");
    number(h,0x4287,4);
    number(h,0x4285,2);
    end(h,top,0);
    put(h,0x18538067,4);
    put(h,0x01ffffffffffffffULL,8);
    top=begin(h,0x1549a966);
    number(h,0x2ad7b1,1000000);
#ifdef MKV_START_POSIX
    const uint64_t start=MKV_START_POSIX(file);
    if(start) {
        // DateUTC is signed nanoseconds from 2001-01-01T00:00:00Z.
        unsigned date=begin(h,0x4461);
        put(h,(start-978307200ULL)*1000000000ULL,8);
        end(h,date,0);
    }
#endif
    string_element(h,0x4d80,"OmniRec");
    string_element(h,0x5741,"OmniRec");
    end(h,top,0);
    top=begin(h,0x1654ae6b);
    unsigned track=begin(h,0xae);
    number(h,0xd7,1); number(h,0x73c5,1); number(h,0x83,1);
    number(h,0x23e383,1000000000u/fps);
    string_element(h,0x86,"V_MPEG4/ISO/AVC");
    unsigned mark=begin(h,0x63a2);
    put(h,1,1); bytes(h,sps+1,3); put(h,0xffe1,2);
    put(h,ns,2); bytes(h,sps,ns);
    put(h,1,1); put(h,np,2); bytes(h,pps,np);
    end(h,mark,0);
    mark=begin(h,0xe0);
    number(h,0xb0,width); number(h,0xba,height);
    end(h,mark,0);
    end(h,track,0);
    track=begin(h,0xae);
    number(h,0xd7,2); number(h,0x73c5,2); number(h,0x83,2);
    string_element(h,0x86,"A_PCM/INT/LIT");
    mark=begin(h,0xe1);
    number(h,0xb5,0x473b8000); // 48000.0 float
    number(h,0x9f,2); number(h,0x6264,16);
    end(h,mark,0);
    end(h,track,0);
    end(h,top,0);
    return MKV_APPEND(file,h->data,h->n);
}

static inline bool mkv_start(MKV_OUTPUT *file) { return mkv_start_ex(file,1280,720,30); }

// Independent clusters allow sequential playback without a final seek table.
// GRC returns one Annex B NAL per video transfer. Pass its payload only.
static bool mkv_block_at(MKV_OUTPUT *file,bool video,bool key,uint32_t ms,int16_t relative,const void *p,unsigned n) {
    Header buf={0}, *h=&buf;
    unsigned cluster=begin(h,0x1f43b675);
    number(h,0xe7,ms);
    unsigned block=begin(h,0xa3);
    put(h,video?0x81:0x82,1);
    put(h,(uint16_t)relative,2);
    put(h,key||!video?0x80:0,1);
    if(video) put(h,n,4);
    end(h,block,n);
    end(h,cluster,n);
    return MKV_APPEND(file,h->data,h->n) && MKV_APPEND(file,p,n);
}
static inline bool mkv_block(MKV_OUTPUT *file,bool video,bool key,uint32_t ms,const void *p,unsigned n) {
    return mkv_block_at(file,video,key,ms,0,p,n);
}
