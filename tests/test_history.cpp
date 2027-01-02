#include "history.hpp"
#include "timestamps.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace omnirec::history;
int main(int argc,char** argv) {
    CatalogRetry retry;
    retry.schedule(100,true,false);
    assert(!retry.ready(349) && retry.ready(350));
    retry.schedule(350,false,false);
    assert(!retry.due && !retry.attempts);
    for(int i=0;i<5;++i) retry.schedule(retry.due,true,false);
    assert(!retry.due);
    retry.schedule(9000,true,true);
    assert(retry.ready(24000));
    retry.schedule(24000,false,false);
    assert(!retry.due);
    Timeline timeline;
    std::vector<Recording> days(12);
    for(size_t i=0;i<days.size();i++) days[i].started=std::string(i<4?"2026-12-19":i<5?"2026-12-18":"2026-12-17")+"T13:41:00+08:00";
    days[4].ended="2026-12-19T00:00:01+08:00";
    timeline.build(days);
    assert((timeline.groups==std::vector<size_t>{0,4,5}));
    for(int y=0;y<=timeline.limit;++y) {
        timeline.scroll=y;
        assert(timeline.thumbOffset()>=0 && timeline.thumbOffset()+timeline.thumbHeight()<=Timeline::Track);
        assert(timeline.pinned()==(y<timeline.top[4]-34?0:y<timeline.top[5]-34?4:5));
        assert(timeline.hit(12)==days.size());
        for(size_t i=0;i<days.size();i++) {
            for(float t:{0.f,.25f,.5f,.75f,1.f}) {
                const auto card=DeleteHold::card(timeline.y(i),360,t);
                assert(card.center>=Timeline::Band && card.center<=Timeline::Height);
                assert(card.width==360-int(342*t) && card.height==78-int(66*t));
            }
            int py=timeline.y(i)+12;
            if(py>=34 && py<Timeline::Height) assert(timeline.hit(py)==i);
        }
    }
    timeline.dragThumb(-1);
    assert(timeline.scroll==0 && timeline.thumbOffset()==0);
    timeline.dragThumb(Timeline::Track);
    assert(timeline.scroll==timeline.limit && timeline.thumbOffset()+timeline.thumbHeight()==Timeline::Track);
    days.erase(days.begin()+4);
    timeline.build(days);
    assert((timeline.groups==std::vector<size_t>{0,4}));
    for(size_t i=0;i<days.size();i++) {
        timeline.reveal(i);
        assert(timeline.y(i)>=34 && timeline.y(i)+81<=Timeline::Height);
    }
    timeline.build({});
    timeline.dragThumb(100);
    assert(timeline.scroll==0 && timeline.first()==0 && timeline.thumbHeight()==Timeline::Track);
    DeleteHold h;
    for(unsigned release:{1u,400u,799u,800u,801u,5100u}) {
        h.begin(100);
        const auto p=h.progress(100+release);
        assert(!h.input(100+release,false,true) && h.phase==DeleteHold::Returning);
        assert(h.progress(100+release)==p);
        h.tick(520+release);
        assert(h.phase==DeleteHold::Idle && !h.input(530+release,true,true));
    }
    static_assert(DeleteHold::travel==800);
    h.begin(1000);
    assert(h.progress(1400)==.5f && h.progress(1799)<1);
    assert(!h.input(1799,true,true));
    assert(!h.input(1800,true,false) && h.progress(1800)==1);
    assert(h.input(1801,true,true));
    h.begin(1701);
    assert(h.input(2501,true,true));
    h.deleted(2501);
    assert(!h.input(2502,true,true));
    assert(h.rowOffset(2501,1,2,false)==0);
    assert(h.rowOffset(2501,2,2,false)==1);
    assert(h.rowOffset(2716,2,2,false)==.5f);
    assert(h.rowOffset(2931,2,2,false)==0);
    assert(h.rowOffset(2501,2,2,true)==0);
    assert(h.rowOffset(2786,2,2,true)<-.9f);
    assert(h.rowOffset(3041,2,2,true)==0);
    h.tick(3100);
    assert(!h.input(3100,true,true) && h.phase==DeleteHold::Idle);
    puts("Delete gate, cancellation, stale and multi-part selections OK");
    assert(argc==2);
    std::ifstream file(argv[1],std::ios::binary);
    std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)),{});
    uint64_t ms=0;
    char stamp[26]{};
    using namespace omnirec::dates;
    assert(read(data.data(),1536,false,stamp) && !strcmp(stamp,"2026-12-18T23:59:58+08:00"));

    assert(read(data.data(),1536,true,stamp) && !strcmp(stamp,"2026-12-19T01:00:01+08:00"));
    for(unsigned n=0;n<64;++n) assert(!read(data.data(),n,true,stamp));
    auto tag=std::search(data.begin(),data.end(),End,End+sizeof(End)-1);
    assert(tag!=data.end());
    auto at=tag-data.begin()-6;
    assert(!read(data.data(),at+EndSize-1,true,stamp));
    uint8_t id[16]={1};
    auto makeSample=[&](unsigned seed,unsigned part) {
        auto sample=std::vector<unsigned char>(data.begin(),data.begin()+1536);
        uint8_t sid[16]={uint8_t(seed)};
        Stamp local{};
        assert(local.set(1797609598,2026,12,18,23,59,58,28800));
        Tags tags(local,sid,part);
        auto base=at-Prefix-StartSize;
        std::memcpy(sample.data()+base,tags.data,Total);
        return sample;
    };
    Catalog c;
    auto one=makeSample(1,1),two=makeSample(1,2),other=makeSample(2,1);
    c.add("任意中文名.MKV",4000000000ull,two.data(),two.size());
    c.add("gameplay backup",3500000000ull,one.data(),one.size());
    c.add("OmniRec-Start-20261218-153025-001.mkv",1000,other.data(),other.size());
    c.add("../escape",888,one.data(),one.size());
    auto broken=makeSample(0,1);
    c.add("zero-id.mkv",100,broken.data(),broken.size());
    broken=makeSample(1,0);
    c.add("zero-part.mkv",100,broken.data(),broken.size());
    broken=one;
    constexpr char writer[]="OmniRec";
    auto app=std::search(broken.begin(),broken.end(),writer,writer+sizeof(writer)-1);
    assert(app!=broken.end());
    *app='X';
    c.add("OmniRec-Start-20261218-153025-002.mkv",999,broken.data(),broken.size());
    c.add("short.mkv",20,one.data(),20);
    c.add("false.mkv",888,one.data()+at-Prefix-StartSize,Total);
    c.finish();
    assert(c.entries.size()==2 && c.bytes==7500001000ull);
    assert(c.entries[0].time()=="23:59:58" && c.entries[0].parts.size()==2);
    assert(c.entries[0].firstName()=="gameplay backup" && c.entries[0].parts[1].number==2);
    Catalog old=c,partial,fresh;
    const auto original=old.entries.data();
    partial.add("one.mkv",2000,one.data(),one.size());
    partial.incomplete=true;
    partial.finish(&old);
    assert(old.entries.size()==2 && old.entries.data()==original);
    fresh.add("two.mkv",3000,two.data(),two.size());
    fresh.finish(&old);
    assert(old.entries.empty() && fresh.entries.data()==original && fresh.entries.size()==1);
    assert(fresh.entries.front().firstName()=="two.mkv" && fresh.bytes==3000);
    Catalog dup;
    dup.add("copy1.mkv",4000,one.data(),one.size());
    dup.add("copy2.mkv",4000,one.data(),one.size());
    dup.add("copy3.mkv",4000,two.data(),two.size());
    dup.finish();
    assert(dup.entries.size()==3);
    for(auto& rec:dup.entries) assert(rec.duplicate && rec.parts.size()==1);
    assert(!unchanged(dup.entries[0],dup.entries[1]));
    auto filtered=c;
    char hex[32];
    idHex(hex,id);
    std::string activeId(hex,sizeof hex);
    filtered.exclude(activeId);
    assert(filtered.entries.size()==1 && filtered.bytes==1000);
    dup.exclude(activeId);
    assert(dup.entries.empty() && !dup.bytes);
    puts("Live group exclusion, closed parts, renamed copies and visible totals OK");
    auto changed=c.entries[0];
    changed.parts[0].group="unrelated";
    assert(!unchanged(c.entries[0],changed));
    puts("Metadata-only recognition, arbitrary rename, duplicate isolation and wrong writer rejection OK");
    assert(unchanged(c.entries[0],c.entries[0]));
    auto copy=c.entries[0];
    copy.parts[0].bytes++;
    assert(!unchanged(c.entries[0],copy));
    copy.parts.pop_back();
    assert(!unchanged(c.entries[0],copy));
    copy.parts[0].name="../OmniRec-NoTime-000001.mkv";
    assert(!unchanged(copy,copy));
    // Inject the calendar fields and UTC offsets supplied by the console.
    // Include non-whole-hour zones and a fall-back across the same local hour.
    {
        auto sample=data;
        auto header=sample.data()+at-omnirec::dates::Prefix-omnirec::dates::StartSize;
        struct ZoneCase { int offset; const char *suffix; };
        for(auto z:{ZoneCase{-43200,"-12:00"}, {-12600,"-03:30"}, {0,"+00:00"},
                    {19800,"+05:30"}, {20700,"+05:45"}, {50400,"+14:00"}}) {
            Stamp local{};
            assert(local.set(1797609598-z.offset+28800,2026,12,18,23,59,58,z.offset));
            Tags tags(local,id,1);
            std::memcpy(header,tags.data,Total);
            assert(read(sample.data(),1536,false,stamp));
            assert(!strcmp(stamp+19,z.suffix));
            assert(!read(sample.data(),1536,true,stamp));
        }
        Stamp before{},after{};
        assert(before.set(1793511000,2026,11,1,1,30,0,-14400));
        assert(after.set(1793514600,2026,11,1,1,30,0,-18000));
        Tags tags(before,id,1);
        Tags::finish(tags.data+Prefix+StartSize,after);
        std::memcpy(header,tags.data,Total);
        assert(read(sample.data(),1536,false,stamp) && !strcmp(stamp,"2026-11-01T01:30:00-04:00"));
        assert(read(sample.data(),1536,true,stamp) && !strcmp(stamp,"2026-11-01T01:30:00-05:00"));
        puts("UTC offsets and independent start/end DST offsets OK");
    }
    data[at]=0xec;
    assert(!read(data.data(),1536,true,stamp) && read(data.data(),1536,false,stamp));
    puts("Embedded dates, midnight, missing end and truncation OK");
    Metadata saved{};
    assert(inspect(data.data(),1536,saved) && saved.durationMs==9000);
    // Older parts end directly after their last cluster.
    constexpr unsigned char cues[]={0x1c,0x53,0xbb,0x6b};
    auto tail=std::find_end(data.begin(),data.end(),cues,cues+4);
    assert(tail!=data.end());
    data.erase(tail,data.end());
    assert(data.size()>16384 && lastTime(data.data()+data.size()-16384,16384,16384,ms));
    assert(ms>=8950 && ms<=9050);
    assert(!lastTime(data.data(),data.size()-1,data.size()-1,ms));
    printf("History grouping, large totals, sorting, truncation and MKV timestamp OK (%llu ms)\n",(unsigned long long)ms);
}
