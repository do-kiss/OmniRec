#pragma once
// Keep the local wall times embedded in the first and last segment.
static std::string recordingRange(const std::string& start,const std::string& end) {
    const bool both=start.size()>=16 && end.size()>=16;
    const bool sameYear=both && !start.compare(0,4,end,0,4);
    const bool sameDay=sameYear && !start.compare(5,5,end,5,5);
    auto stamp=[](const std::string& iso,bool omitYear,bool omitDate) -> std::string {
        if(iso.size()<16) return "—";
        const auto time=iso.substr(11,5);
        if(omitDate) return time;
        return (omitYear?iso.substr(5,5):iso.substr(0,10))+" "+time;
    };
    if(start.size()<16 && end.size()<16) return "—";
    return stamp(start,false,false)+(chinese?"～":" – ")+stamp(end,sameYear,sameDay);
}

// The idle hint stops at the first playable OmniRec header. Only X walks
// the rest of the directory and opens media tables. Release the transient
// catalog, per-part file handles and legacy reader once the card is ready.
class LastRecording {
    struct Work {
        omnirec::Object<RecordingFiles<4>> files=omnirec::tryObject<RecordingFiles<4>>();
        hist::Catalog catalog;
        hist::Recording entry;
        MediaScan media;
    };
    omnirec::Object<Work> work;
    bool checked=false,found=false,shown=false,cached=false;
    static bool playable(const hist::Part& p) {
        return !p.interrupted && (p.durationMs || !p.ended.empty());
    }
    void finish(const hist::Recording& entry,const omnirec::media::Summary& s) {
        size=sizeText(entry.bytes);
        uint64_t ms=0;
        for(const auto& p:entry.parts) {
            if(!p.durationMs) { ms=0; break; }
            ms+=p.durationMs;
        }
        if(!ms) ms=(s.mediaUs+500)/1000;
        length=duration((ms+500)/1000);
        char fps[32];
        snprintf(fps,sizeof fps,"%.2f FPS",s.fps());
        video=(s.mixedResolution?std::string(tr("Mixed")):std::to_string(s.height)+"p")+" · "+fps;
        format=s.mixedFormat?tr("Mixed"):s.mp4?"MP4":"MKV";
        format+=" · ";
        format+=!s.audioParts?tr("No audio"):s.mixedAudio || s.audioParts!=s.parts?tr("Mixed"):"PCM";
        range=recordingRange(entry.started,entry.ended);
        cached=true;
        work.reset();
    }
    const char *unavailable(bool error) {
        shown=found=false;
        checked=true;
        work.reset();
        return error?tr("Unreadable"):tr("No recordings yet");
    }
public:
    std::string size,length,video,format,range;
    bool hint() const { return found && !shown; }
    bool viewing() const { return shown; }
    bool ready() const { return shown && cached; }
    void reset() {
        checked=found=shown=cached=false;
        work.reset();
    }
    bool toggle() {
        if(checked && !found) return false;
        shown=!shown;
        if(!shown && work) { work.reset(); checked=found; }
        return true;
    }
    const char *update() {
        if(checked && (!shown || cached)) return nullptr;
        if(!work) {
            work=omnirec::tryObject<Work>();
            if(!work || !work->files || work->files->lowMemory()) {
                const bool requested=shown;
                unavailable(true);
                return requested?tr("Low memory"):nullptr;
            }
        }
        auto& w=*work;
        if(w.files) {
            const auto until=armGetSystemTick()+armNsToTicks(1500000);
            for(unsigned i=0;i<8;++i) {
                if(!w.files->step(w.catalog)) {
                    if(!shown) { unavailable(false); return nullptr; }
                    if(w.files->failed) return unavailable(true);
                    w.files.reset();
                    w.catalog.finish();
                    for(auto& rec:w.catalog.entries) {
                        if(!rec.parts.empty() && std::all_of(rec.parts.begin(),rec.parts.end(),playable)) {
                            w.entry=std::move(rec);
                            break;
                        }
                    }
                    if(w.entry.parts.empty()) return unavailable(w.catalog.incomplete);
                    w.catalog={};
                    checked=found=true;
                    break;
                }
                if(!shown && !w.catalog.files.empty()) {
                    if(playable(w.catalog.files.back())) {
                        checked=found=true;
                        work.reset();
                        return nullptr;
                    }
                    w.catalog.files.clear();
                }
                if(armGetSystemTick()>=until) break;
            }
            if(w.files) return nullptr;
        }
        w.media.inspectPart(w.entry);
        if(w.media.failed) return unavailable(true);
        if(w.media.complete(w.entry)) finish(w.entry,w.media.summary);
        return nullptr;
    }
};
