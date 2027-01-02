#pragma once
#include <tuple>
#include "heap_buffer.hpp"
#include "history.hpp"

namespace omnirec::history {
// Borrow the displayed parts until the entire batch has been verified. Keep a
// bit per match for missing/duplicate reads, never a second set of filenames.
class DeleteCheck {
    struct Match {
        const Part* part;
        bool required,seen;
        auto key() const {
            return std::tuple(std::string_view(part->group),part->number,std::string_view(part->name));
        }
    };
    Buffer<Match> matches;
    size_t count=0;
    bool changed=false;
public:
    enum Result { Valid, Changed, ReadError, LowMemory };
    bool incomplete=false;
    Result prepare(const std::vector<Recording>& rows,const Selection& marks,size_t selected) {
        bool copies=false;
        size_t parts=0,siblings=0;
        for(size_t i=0;i<rows.size();++i) {
            const auto& entry=rows[i];
            if(marks.target(i,selected)) {
                if(entry.parts.empty()) return Changed;
                parts+=entry.parts.size();
                copies|=entry.duplicate;
            } else if(entry.duplicate) siblings+=entry.parts.size();
        }
        if(!parts) return Changed;
        matches=tryBuffer<Match>(parts+(copies?siblings:0));
        if(!matches) return LowMemory;
        for(size_t i=0;i<rows.size();++i) {
            const bool target=marks.target(i,selected);
            if(!target && !(copies && rows[i].duplicate)) continue;
            for(const auto& p:rows[i].parts) {
                if(!safeName(p.name)) return Changed;
                matches[count++]={&p,target,false};
            }
        }
        auto first=matches.get(),last=first+count;
        std::sort(first,last,[](const Match& a,const Match& b){return a.key()<b.key();});
        // A copy can become a normal recording when a sibling disappears.
        // Verify the whole affected group, but only unlink the chosen files.
        if(copies) for(auto begin=first;begin!=last;) {
            auto end=begin+1;
            bool required=begin->required;
            while(end!=last && end->part->group==begin->part->group) required|=(end++)->required;
            for(auto it=begin;it!=end;++it) it->required=required;
            begin=end;
        }
        return Valid;
    }
    void inspect(const char *name,uint64_t bytes,const dates::Metadata& m) {
        const auto key=std::tuple(std::string_view(m.id),m.part,std::string_view(name));
        auto first=matches.get(),last=first+count;
        auto it=std::lower_bound(first,last,key,[](const Match& match,const auto& k){return match.key()<k;});
        if(it==last || it->key()!=key) {
            // Either neighbour can identify a new part of a selected group.
            auto related=[&](const Match& item){return item.required && item.part->group==m.id;};
            if((it!=last && related(*it)) || (it!=first && related(*(it-1)))) changed=true;
            return;
        }
        if(!it->required) return;
        const Part& p=*it->part;
        if(it->seen || bytes!=p.bytes || p.started!=m.start || p.ended!=m.end ||
           p.durationMs!=m.durationMs || p.interrupted!=m.interrupted) changed=true;
        it->seen=true;
    }
    void add(const char* name,uint64_t bytes,const unsigned char* header,size_t n) {
        dates::Metadata m{};
        if(dates::inspect(header,n,m)) inspect(name,bytes,m);
    }
    Result result() const {
        if(changed) return Changed;
        for(size_t i=0;i<count;++i)
            if(matches[i].required && !matches[i].seen) return Changed;
        return Valid;
    }
};
}
