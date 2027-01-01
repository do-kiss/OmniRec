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

#include "mkv_index.hpp"
using omnirec::matroska::Header;
using omnirec::matroska::MkvIndex;
using omnirec::matroska::put;
using omnirec::matroska::begin;
using omnirec::matroska::end;
using omnirec::matroska::number;
static void bytes(Header *h,const void *p,size_t n) {
    memcpy(h->data+h->n,p,n);
    h->n+=n;
}
static void string_element(Header *h,unsigned id,const char *s) {
    unsigned mark=begin(h,id);
    bytes(h,s,strlen(s));
    end(h,mark,0);
}
static bool mkv_start_ex(MKV_OUTPUT *file,unsigned width,unsigned height,unsigned fps,MkvIndex& index,bool sound) {
    using namespace omnirec::dates;
    Header buf={0}, *h=&buf;
    unsigned top=begin(h,0x1a45dfa3);
    string_element(h,0x4282,"matroska");
    number(h,0x4287,4);
    number(h,0x4285,2);
    end(h,top,0);
    put(h,0x18538067,4);
    put(h,0x01ffffffffffffffULL,8);
    index.base=h->n;
    index.count=index.remaining=0;
    index.stride=1;
    static_assert(SeekBytes<129);
    put(h,0xec,1); put(h,0x80+SeekBytes-2,1);
    h->n+=SeekBytes-2;
    top=begin(h,0x1549a966);
    number(h,0x2ad7b1,1000000);
    if(h->n!=index.base+SeekBytes+DurationOffset) return false;
    put(h,0xec89,2); h->n+=9; // Void until Duration is known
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
    index.tracks=h->n-index.base;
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
    if(sound) {
        track=begin(h,0xae);
        number(h,0xd7,2); number(h,0x73c5,2); number(h,0x83,2);
        string_element(h,0x86,"A_PCM/INT/LIT");
        mark=begin(h,0xe1);
        number(h,0xb5,0x473b8000); // 48000.0 float
        number(h,0x9f,2); number(h,0x6264,16);
        end(h,mark,0);
        end(h,track,0);
    }
    end(h,top,0);
    index.tags=h->n-index.base;
    return MKV_APPEND(file,h->data,h->n);
}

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
