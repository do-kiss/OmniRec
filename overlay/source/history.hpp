#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "timestamps.hpp"

namespace omnirec::history {
inline bool safeName(std::string_view s) {
    return !s.empty() && s!="." && s!=".." && s.find_first_of("/\\:")==std::string::npos &&
           s.find('\0')==std::string::npos;
}
struct Part {
    std::string name;
    uint64_t bytes;
    unsigned number;
    std::string group,started,ended;
    uint64_t durationMs=0;
    bool interrupted=false;
};
struct Recording {
    std::string key;
    uint64_t bytes=0;
    std::vector<Part> parts;
    std::string started,ended,length;
    bool duplicate=false;
    // Reuse each survivor's slot for the slide instead of growing a second list.
    int slide=0;
    bool interrupted() const { return !parts.empty() && parts.back().interrupted; }
    const std::string& firstName() const { return parts.front().name; }
    std::string day() const { return started.empty()?"Unknown":started.substr(0,10); }
    std::string time() const { return started.empty()?"Unknown":started.substr(11,8); }
};
struct Selection {
    std::vector<uint8_t> flags;
    size_t count=0,files=0;
    bool adding=false;
    void clear() { flags.clear(); count=files=0; adding=false; }
    bool all(size_t total) const { return count && count==total; }
    void toggleAll(const std::vector<Recording>& entries) {
        if(entries.empty() || all(entries.size())) { clear(); return; }
        flags.assign(entries.size(),1);
        count=entries.size();
        files=0;
        for(const auto& entry:entries) files+=entry.parts.size();
    }
    bool marked(size_t i) const { return i<flags.size() && flags[i]; }
    bool target(size_t i,size_t focus) const { return count?marked(i):i==focus; }
    void paint(size_t i,const std::vector<Recording>& entries,bool start) {
        if(i>=entries.size()) return;
        if(start) adding=!marked(i);
        if(marked(i)==adding) return;
        if(flags.empty()) flags.resize(entries.size());
        flags[i]=adding;
        if(adding) { ++count; files+=entries[i].parts.size(); }
        else { --count; files-=entries[i].parts.size(); }
    }
};
// Retry transient SD errors without continuously rescanning a genuinely empty folder.
struct CatalogRetry {
    uint64_t due=0;
    unsigned attempts=0;
    void schedule(uint64_t now,bool empty,bool incomplete) {
        static constexpr unsigned delays[]={250,750,2000,5000};
        due=0;
        if(!empty && !incomplete) { attempts=0; return; }
        if(attempts<4) due=now+delays[attempts++];
        else if(incomplete) due=now+15000;
    }
    bool ready(uint64_t now) const { return due && now>=due; }
};
struct Catalog {
    bool incomplete=false;
    std::vector<Recording> entries;
    std::vector<Part> files;
    uint64_t bytes=0;
    void add(const char* name,uint64_t size,const unsigned char* header,size_t n) {
        dates::Metadata m{};
        if(!size || !safeName(name) || !dates::inspect(header,n,m)) return;
        files.push_back({name,size,m.part,m.id,m.start,m.end,m.durationMs,m.interrupted});
        bytes+=size;
    }
    // A live session may have closed several parts already. The group in
    // each file also covers renamed files and separately listed duplicates.
    void exclude(const std::string& group) {
        if(group.empty()) return;
        entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const Recording& item) {
            if(item.parts.empty() || item.parts.front().group!=group) return false;
            bytes-=item.bytes;
            return true;
        }),entries.end());
    }
    void finish(Catalog *previous=nullptr) {
        // On a successful retry, release the old strings and reuse the row
        // storage before building any new rows. An incomplete retry may still
        // need the original list if it found fewer recordings.
        if(previous && !incomplete) {
            previous->entries.clear();
            entries.swap(previous->entries);
        }
        std::sort(files.begin(),files.end(),[](const Part& a,const Part& b) {
            if(a.group!=b.group) return a.group<b.group;
            return a.number!=b.number?a.number<b.number:a.name<b.name;
        });
        for(size_t i=0;i<files.size();) {
            size_t end=i+1;
            bool duplicate=false;
            while(end<files.size() && files[end].group==files[i].group) {
                duplicate|=files[end-1].number==files[end].number;
                ++end;
            }
            // A copied part is ambiguous. Never put two copies into a single
            // destructive action or guess which one belongs to the original.
            while(i<end) {
                auto& rec=entries.emplace_back();
                rec.duplicate=duplicate;
                rec.key=files[i].group;
                if(duplicate) rec.key+="/"+files[i].name;
                rec.started=files[i].started;
                if(!duplicate && end-i>1) rec.parts.reserve(end-i);
                do {
                    rec.bytes+=files[i].bytes;
                    rec.parts.push_back(std::move(files[i++]));
                } while(!duplicate && i<end);
                rec.ended=rec.parts.back().ended;
            }
        }
        std::vector<Part>().swap(files);
        std::sort(entries.begin(),entries.end(),[](const Recording& a,const Recording& b){
            return a.started==b.started?a.key<b.key:a.started>b.started;
        });
    }
};
// Entries are ordered by local start time. Keep the top band's date pinned
// until the next date reaches the top, regardless of the selected row.
struct Timeline {
    static constexpr int Band=34, Row=81, Height=416;
    // Partially visible first and last rows, plus one target beyond either edge.
    static constexpr size_t MaxFlights=(Height-Band+Row-1)/Row+1+2;
    std::vector<int> top;
    std::vector<size_t> groups;
    int scroll=0,limit=0;
    void build(const std::vector<Recording>& entries) {
        top.clear(); groups.clear();
        int y=0;
        for(size_t i=0;i<entries.size();++i) {
            if(!i || entries[i].day()!=entries[i-1].day()) {
                groups.push_back(i);
                y+=Band;
            }
            top.push_back(y);
            y+=Row;
        }
        limit=std::max(0,y-Height);
        scroll=std::clamp(scroll,0,limit);
    }
    size_t pinned() const {
        if(groups.empty()) return 0;
        auto it=std::upper_bound(groups.begin(),groups.end(),scroll,
            [this](int y,size_t i){return y<top[i]-Band;});
        return it==groups.begin()?0:*--it;
    }
    static constexpr int Track=Height-Band;
    int thumbHeight() const { return std::max(30,Track*Track/(Track+limit)); }
    int thumbOffset() const {
        return limit?int(int64_t(scroll)*(Track-thumbHeight())/limit):0;
    }
    void dragThumb(int top) {
        const int travel=Track-thumbHeight();
        if(travel) scroll=int(int64_t(std::clamp(top,0,travel))*limit/travel);
    }
    int y(size_t i) const { return top[i]-scroll; }
    bool header(size_t i) const { return !i || top[i]-top[i-1]>Row; }
    size_t first() const {
        return std::upper_bound(top.begin(),top.end(),scroll+Band-Row)-top.begin();
    }
    void reveal(size_t i) {
        if(i>=top.size()) return;
        if(y(i)<Band) scroll=top[i]-Band;
        if(y(i)+Row>Height) scroll=top[i]+Row-Height;
    }
    size_t hit(int py) const {
        if(py<Band || py>=Height) return top.size();
        auto it=std::upper_bound(top.begin(),top.end(),scroll+py);
        if(it==top.begin() || scroll+py>=*(it-1)+Row) return top.size();
        return size_t(it-top.begin()-1);
    }
};
inline uint32_t be32(const unsigned char *p) {
    return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];
}
// OmniRec writes one SimpleBlock per Cluster. Validate both declared
// sizes against EOF so a truncated file cannot masquerade as a complete one.
inline bool lastTime(const unsigned char* p,size_t n,uint64_t toEnd,uint64_t& milliseconds) {
    for(size_t i=0;i+26<=n;i++) {
        const auto* q=p+i;
        if(q[0]!=31 || be32(q)!=0x1f43b675 || q[8]!=0xe7 || be32(q+9)!=0x10000004 ||
           q[17]!=0xa3 || (q[22]!=0x81 && q[22]!=0x82)) continue;
        uint64_t len=toEnd-i;
        if(len<26 || be32(q+4)!=0x10000000ULL+len-8 || be32(q+18)!=0x10000000ULL+len-22) continue;
        milliseconds=be32(q+13);
        if(q[22]==0x82) milliseconds+=(len-26)/192;
        return true;
    }
    return false;
}
}

namespace omnirec::history {
// Time-based animation and input gate shared with the host tests.
struct DeleteHold {
    enum Phase { Idle, Flying, Ready, Returning, Dissolving };
    Phase phase=Idle;
    uint64_t since=0;
    float origin=0;
    static constexpr unsigned travel=800,back=420,burst=540;
    static float ease(float t) { return t<=0?0:t>=1?1:t*t*(3-2*t); }
    struct Card { int center,width,height; };
    static Card card(int rowTop,int width,float t) {
        constexpr int height=Timeline::Row-3;
        // Only the origin is bounded by the viewport. All cards share the same scale.
        return {std::clamp(rowTop+height/2,Timeline::Band,Timeline::Height),
                width-int((width-18)*t),height-int((height-12)*t)};
    }
    float progress(uint64_t now) const {
        if(phase==Idle) return 0;
        if(phase==Returning) return origin*(1-ease(float(now-since)/back));
        if(phase==Flying) return ease(float(now-since)/travel);
        return 1;
    }
    // Collapse the deleted slot first, then ease the viewport back at the tail.
    float rowOffset(uint64_t now, size_t index, size_t erased, bool scrollBack) const {
        if(phase!=Dissolving) return 0;
        const float elapsed=float(now-since);
        const float gap=index>=erased ? 1-ease(elapsed/(scrollBack?325.f:430.f)) : 0;
        const float scroll=scrollBack ? 1-ease((elapsed-285.f)/255.f) : 0;
        return gap-scroll;
    }
    void begin(uint64_t now) { phase=Flying; since=now; }
    void cancel(uint64_t now) {
        origin=progress(now);
        phase=Returning; since=now;
    }
    bool input(uint64_t now,bool zrHeld,bool freshA) {
        if(phase!=Flying && phase!=Ready) return false;
        if(!zrHeld) { cancel(now); return false; }
        if(now-since>=travel) phase=Ready;
        return phase==Ready && freshA;
    }
    void deleted(uint64_t now) { phase=Dissolving; since=now; }
    void tick(uint64_t now) {
        if((phase==Returning && now-since>=back) || (phase==Dissolving && now-since>=burst)) phase=Idle;
    }
};
inline bool unchanged(const Recording& selected,const Recording& fresh) {
    if(selected.key!=fresh.key || selected.parts.empty() || selected.parts.size()!=fresh.parts.size()) return false;
    for(size_t i=0;i<selected.parts.size();++i) {
        auto &p=selected.parts[i],&q=fresh.parts[i];
        if(!safeName(p.name) || p.name!=q.name || p.bytes!=q.bytes || p.group!=q.group ||
           p.number!=q.number || p.started!=q.started || p.ended!=q.ended || p.durationMs!=q.durationMs || p.interrupted!=q.interrupted) return false;
    }
    return true;
}
}
