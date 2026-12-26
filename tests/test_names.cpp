#include "features.hpp"
#include "history.hpp"
#include <cassert>
#include <set>
#include <string>
#include <cstdio>
using namespace omnirec;
int main() {
    using namespace omnirec::names;
    char date[32]{},len[32]{};
    dateDigits(date,"2026-12-18T15:30:25+09:00");
    durationDigits(len,259200);
    assert(!strcmp(date,"20261218153025") && !strcmp(len,"000419"));
    char range[32]{};
    assert(rangeDigits(range,date,"2026-12-19T01:23:45-03:30"));
    assert(!strcmp(range,"2026121815302520261219012345"));
    std::set<std::string> generated;
    for(unsigned rule=0;rule<Count;++rule) {
        for(unsigned i=0;i<6;i++) {
            auto cfg=withNaming(withPosition(Default,i),rule);
            assert(valid(cfg) && naming(cfg)==rule && position(cfg)==i);
            assert(naming(withPosition(withTransparency(withMode(cfg,3),97),4))==rule);
        }
        Stem stemName{};
        const char* digits=basis(rule)==Duration?len:basis(rule)==Range?range:date;
        for(unsigned n:{0u,1u,9999u}) {
            assert(stem(stemName,rule,digits,n));
            assert(!strncmp(stemName,"OmniRec",7) || !strncmp(stemName,"OR_",3));
            if(basis(rule)==Range) {
                assert(strstr(stemName,style(rule)==2?"2026-12-19":"20261219"));
                assert(strstr(stemName,style(rule)==2?"2026-12-18":"20261218"));
            }
            Stem plain{};
            assert(stem(plain,rule|NoPrefix,digits,n));
            assert(!strcmp(plain,stemName+(style(rule)==1?3:8)));
            assert(valid(withNaming(Default,rule|NoPrefix)));
            assert(generated.insert(stemName).second);
            Filename single{},first{},second{};
            filename(single,stemName);
            filename(first,stemName,1);
            filename(second,stemName,2);
            const std::string base(stemName);
            assert(single==base.substr(0,base.size()-1)+".mkv");
            assert(first==base+"001.mkv" && second==base+"002.mkv");
            Stem source{};
            assert(initialStem(source,style(rule),date,0));
            if(basis(rule)!=Start && n==0) {
                for(bool collision:{false,true}) {
                    unsigned moves=0;
                    auto busy=[&](const char *dest,unsigned idx){
                        assert(idx==0);
                        return collision && std::string(dest)==base;
                    };
                    auto rename=[&](const char *from,const char *dest,unsigned idx){
                        assert(!strcmp(source,from) && idx==0);
                        Filename result{};
                        filename(result,dest,idx);
                        assert(result==base.substr(0,base.size()-1)+(collision?"~1.mkv":".mkv"));
                        ++moves;
                        return true;
                    };
                    assert(finalize(source,1,rule,digits,busy,rename) && moves==1);
                }
            }
        }
        if(basis(rule)==Duration) {
            char longDigits[32]{};
            durationDigits(longDigits,360000000);
            assert(stem(stemName,rule,longDigits));
            assert(strstr(stemName,"100"));
        }
    }
    Stem fallback{};
    Filename unknown{};
    assert(initialStem(fallback,0,"",0));
    filename(unknown,fallback);
    assert(!strcmp(unknown,"OmniRec-NoTime.mkv"));
    filename(unknown,fallback,1);
    assert(!strcmp(unknown,"OmniRec-NoTime-001.mkv"));
    assert(!valid(withNaming(Default,Count)));
    std::set<std::string> files={"src1","src2","src3","OmniRec-00h04m19s-2"};
    const auto original=files;
    auto exists=[&](const char *base,unsigned i){return files.count(base+std::to_string(i));};
    bool fail=true;
    auto move=[&](const char *from,const char *to,unsigned i) {
        auto a=from+std::to_string(i),b=to+std::to_string(i);
        if(i==3 && fail) return false;
        assert(files.count(a) && !files.count(b));
        files.erase(a); files.insert(b);return true;
    };
    assert(!finalize("src",3,6,len,exists,move) && files==original);
    fail=false;
    assert(finalize("src",3,6,len,exists,move));
    assert(files.size()==4 && files.count("OmniRec-00h04m19s~1-3") && files.count("OmniRec-00h04m19s-2"));
    assert(finalize("OmniRec-00h04m19s~1-",3,9,range,exists,move));
    assert(files.count("OmniRec-Start-20261218-153025-End-20261219-012345-3"));
    puts("12 naming combinations, single and split filenames, missing clock, collisions and rollback OK");
}
