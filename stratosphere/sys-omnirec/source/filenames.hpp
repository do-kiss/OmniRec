#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
namespace omnirec::names {
// Each # consumes one digit. The final separator precedes the part number.
constexpr unsigned Styles=3;
constexpr unsigned NoPrefix=0x80;
constexpr unsigned pattern(unsigned rule) { return rule&~NoPrefix; }
constexpr bool prefixed(unsigned rule) { return !(rule&NoPrefix); }
enum Basis : unsigned { Start, End, Duration, Range };
constexpr const char *patterns[]={
    "OmniRec-Start-########-######-","OR_S##############_","OmniRec_Start_####-##-##_##-##-##_",
    "OmniRec-End-########-######-","OR_E##############_","OmniRec_End_####-##-##_##-##-##_",
    "OmniRec-##h##m##s-","OR_D######_", "OmniRec_##h-##m-##s_",
    "OmniRec-Start-########-######-End-########-######-",
    "OR_S##############_E##############_",
    "OmniRec_Start_####-##-##_##-##-##_End_####-##-##_##-##-##_"
};
constexpr unsigned Count=sizeof patterns/sizeof *patterns;
constexpr unsigned Bases=Count/Styles;
using Stem=char[96];
constexpr unsigned basis(unsigned rule) { return pattern(rule)/Styles; }
constexpr unsigned style(unsigned rule) { return pattern(rule)%Styles; }
inline void dateDigits(char (&out)[32],const char* d) {
    std::snprintf(out,sizeof out,"%.4s%.2s%.2s%.2s%.2s%.2s",d,d+5,d+8,d+11,d+14,d+17);
}
inline void durationDigits(char (&out)[32],uint64_t ms) {
    auto seconds=(ms+500)/1000;
    std::snprintf(out,sizeof out,"%02llu%02u%02u",(unsigned long long)(seconds/3600),unsigned(seconds/60%60),unsigned(seconds%60));
}
inline bool rangeDigits(char (&out)[32],const char* start,const char* endIso) {
    if(std::strlen(start)!=14 || std::strlen(endIso)<19) return false;
    char finish[32]{};
    dateDigits(finish,endIso);
    std::memcpy(out,start,14);
    std::memcpy(out+14,finish,15);
    return true;
}
inline bool stem(Stem& out,unsigned rule,const char *digits,unsigned copy=0) {
    if(pattern(rule)>=Count || copy>9999) return false;
    unsigned n=0;
    const size_t len=std::strlen(digits);
    if(basis(rule)==Duration?(len<6 || len>12):(len!=(basis(rule)==Range?28u:14u))) return false;
    bool extend=basis(rule)==Duration;
    const char *start=patterns[pattern(rule)];
    if(!prefixed(rule)) start+=style(rule)==1?3:8;
    for(const char *p=start;*p;p++) {
        if(*p=='#') {
            unsigned repeat=extend?len-5:1;
            extend=false;
            while(repeat--) {
                if(*digits<'0'||*digits>'9') return false;
                out[n++]=*digits++;
            }
        } else out[n++]=*p;
    }
    if(copy) std::snprintf(out+n-1,sizeof(out)-n+1,"~%u%c",copy,out[n-1]);
    else out[n]=0;
    return true;
}
// The trailing separator belongs to the part suffix, never to a single file.
using Filename=char[112];
inline void filename(Filename& out,const char* base,unsigned part=0,bool mp4=false) {
    const char *ext=mp4?".mp4":".mkv";
    if(part) std::snprintf(out,sizeof out,"%s%03u%s",base,part,ext);
    else std::snprintf(out,sizeof out,"%.*s%s",int(std::strlen(base))-1,base,ext);
}
inline bool initialStem(Stem& out,unsigned rule,const char *digits,unsigned copy) {
    if(*digits) return stem(out,rule,digits,copy);
    if(copy>9999 || pattern(rule)>=Count) return false;
    const char *prefix=prefixed(rule)?"OmniRec-":"";
    if(copy) std::snprintf(out,sizeof out,"%sNoTime~%u-",prefix,copy);
    else std::snprintf(out,sizeof out,"%sNoTime-",prefix);
    return true;
}
// All parts share a stem. Do not overwrite an existing target, and restore
// previously renamed parts when a later operation fails.
template<class Exists,class Move>
bool finalize(const char *source,unsigned count,unsigned rule,const char *digits,Exists exists,Move move) {
    Stem dest{};
    if(!count || !*source) return false;
    for(unsigned copy=0;copy<=9999;++copy) {
        if(!stem(dest,rule,digits,copy)) return false;
        if(count==1) {
            if(exists(dest,0)) continue;
            return move(source,dest,0);
        }
        bool busy=false;
        for(unsigned i=1;i<=count;++i) if(exists(dest,i)) { busy=true; break; }
        if(busy) continue;
        for(unsigned i=1;i<=count;++i) if(!move(source,dest,i)) {
            while(--i) move(dest,source,i);
            return false;
        }
        return true;
    }
    return false;
}
}
