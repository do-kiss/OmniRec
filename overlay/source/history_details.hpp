// Only one small tail read per frame. The history and details share the result.
class DurationScan {
    static constexpr size_t Chunk=16384;
    omnirec::Buffer<unsigned char> buf;
    size_t part=0;
    u64 scanned=0,totalMs=0;
    FsFile file{};
    bool opened=false;
    hist::Recording *target=nullptr;
    void closeFile() { if(opened) fsFileClose(&file); opened=false; }
public:
    ~DurationScan() { closeFile(); }
    void reset() { closeFile(); target=nullptr; part=0; scanned=totalMs=0; }
    void release() { reset(); buf.reset(); }
    void step(hist::Recording& rec) {
        if(!rec.length.empty()) return;
        if(rec.interrupted()) { rec.length=tr("Interrupted"); reset(); return; }
        if(target!=&rec) { reset(); target=&rec; }
        auto complete=[&](uint64_t ms) {
            totalMs+=ms;
            closeFile();
            if(++part==rec.parts.size()) {
                rec.length=totalMs<1000?tr("Under 1 s"):duration((totalMs+500)/1000);
                reset();
            }
        };
        auto fail=[&] { rec.length=tr("Unreadable"); reset(); };
        const auto& f=rec.parts[part];
        if(f.durationMs) { complete(f.durationMs); return; }
        if(!buf) buf=omnirec::tryBuffer<unsigned char>(Chunk+25);
        if(!buf) { fail(); return; }
        if(!opened) {
            auto fs=fsdevGetDeviceFileSystem("sdmc");
            const std::string path=recordPath(f.name);
            if(!fs || R_FAILED(fsFsOpenFile(fs,path.c_str(),FsOpenMode_Read,&file))) { fail(); return; }
            opened=true;
            scanned=0;
        }
        const u64 end=f.bytes-scanned;
        const u64 offset=end>Chunk?end-Chunk:0;
        const size_t count=end-offset+(scanned?25:0);
        u64 read=0;
        if(R_FAILED(fsFileRead(&file,offset,buf.get(),count,FsReadOption_None,&read)) || read!=count) { fail(); return; }
        uint64_t ms=0;
        scanned=f.bytes-offset;
        if(hist::lastTime(buf.get(),count,scanned,ms)) {
            complete(ms);
        } else if(!offset || scanned>=0x224000) fail();
    }
};
static std::string rangeText(const hist::Recording& rec) {
    if(rec.started.empty()) return tr("Start unknown");
    return rec.time()+(chinese?"～":" – ")+(rec.ended.empty()?std::string(tr("Unknown")):rec.ended.substr(11,8));
}
static const std::string& lengthText(const hist::Recording& rec) {
    static const std::string pending=tr("Reading…");
    return rec.length.empty()?pending:rec.length;
}
class RecordDetails : public tsl::Gui, private MediaScan {
    hist::Recording& entry;
    bool& refresh;
    omnirec::Object<RecoverySD> repair;
    Item* recover=nullptr;
    u64 checkAt=0;
    unsigned progress=0;
    bool idle() {
        std::string group;
        bool busy=false;
        return readWriter(group,busy) && !busy && group.empty();
    }
    void abortRepair(const char *message) {
        repair.reset();
        recover->setValue(message);
        recover->setValueColor(errorInk());
        recover->shakeHighlight(tsl::FocusDirection::Right,true);
    }
    void startRepair() {
        if(repair || refresh) return;
        if(!idle()) return abortRepair(tr("Wait for recording and saving to finish"));
        scan.release();
        repair=omnirec::tryObject<RecoverySD>();
        if(!repair) return abortRepair(tr("Low memory"));
        if(!repair->begin(entry.parts.back())) return abortRepair(tr("Recovery failed"));
        checkAt=uiTime()+500;
        progress=0;
        recover->clearValueColor();
        recover->setValue("0%");
    }
    void recoverStep() {
        using Status=omnirec::recovery::Result;
        if(uiTime()>=checkAt) {
            if(!idle()) return abortRepair(tr("Wait for recording and saving to finish"));
            checkAt=uiTime()+500;
        }
        const auto result=repair->tick();
        if(result==Status::Saved) {
            repair.reset();
            refresh=true;
            recover->setValue(tr("Copy saved"));
            recover->isLocked=true;
        } else if(result!=Status::Working) {
            abortRepair(result==Status::LowSpace?tr("Low space"):tr("Recovery failed"));
        } else if(progress!=repair->job.percent()) {
            progress=repair->job.percent();
            recover->setValue(std::to_string(progress)+"%");
        }
    }
    u64 errorSince=0;
    DurationScan scan;
    static std::string decimal(double n,const char* unit) {
        char value[48];
        snprintf(value,sizeof value,"%.2f %s",n,unit);
        return value;
    }
    void draw(Renderer *r,int x,int y,int w) {
        using namespace tsl::style::color;
        const bool audio=complete(entry) && summary.audioParts;
        const int spacing=audio?25:31;
        int baseline=y+27;
        auto line=[&](const char *label,const std::string& value,bool highlight=false) {
            const auto pair=layout::row(r,label,value,w-32,18,highlight?20:18);
            paintLine(r,pair.left,x+16,baseline,Renderer::a(ColorDescription));
            const bool error=value==tr("Unreadable") || value==tr("Interrupted");
            if(error && !errorSince) errorSince=uiTime();
            paintLine(r,pair.right,x+w-16-pair.right.width+(error?shake(uiTime()-errorSince):0),baseline,
                      Renderer::a(error?errorInk():highlight?ColorHighlight:ColorText));
            baseline+=spacing;
        };
        auto section=[&](const char* title,const std::string& value) {
            r->drawRect(x+16,baseline-spacing+14,w-32,1,Renderer::a(tsl::headerSeparatorColor));
            baseline+=12;
            line(title,value,true);
        };
        auto display=[](const std::string& stamp) {
            return stamp.empty()?std::string(tr("Unknown")):stamp.substr(0,10)+"  "+stamp.substr(11,8);
        };
        line(tr("Video length"),lengthText(entry),true);
        line(tr("File size"),sizeText(entry.bytes));
        line(tr("Start time"),display(entry.started));
        line(tr("End time"),display(entry.ended));
        if(entry.parts.size()>1) line(tr("Parts"),std::to_string(entry.parts.size()));
        if(entry.interrupted()) return;
        if(!complete(entry)) {
            if(failed) section(tr("Video"),tr("Unreadable"));
            else {
                const unsigned progress=(summary.parts*100ULL+(reader?reader->progress():0))/entry.parts.size();
                section(tr("Video"),std::string(tr("Reading…"))+" "+std::to_string(progress)+"%");
            }
            return;
        }
        const auto& s=summary;
        const char* profile=s.mixedProfile?"":s.profile==100?" High":s.profile==77?" Main":
                            s.profile==66?" Baseline":"";
        line(tr("Overall bitrate"),decimal(entry.bytes*8.0/s.mediaUs,"Mbps"));
        section(tr("Video"),std::string(s.mixedFormat?tr("Mixed"):s.mp4?"MP4":"MKV")+" · H.264"+profile);
        line(tr("Resolution"),s.mixedResolution?tr("Mixed"):std::to_string(s.width)+" × "+std::to_string(s.height));
        line(tr("Frames"),std::to_string(s.frames));
        line(tr("Average FPS"),decimal(s.fps(),"FPS"));
        line(tr("Video bitrate"),decimal(s.mbps(),"Mbps"));
        if(audio) {
            section(tr("Audio"),s.mixedAudio || s.audioParts!=s.parts?tr("Mixed"):
                    "PCM "+std::to_string(s.bits)+"-bit");
            if(!s.mixedAudio) {
                const auto hz=s.hz%1000?std::to_string(s.hz)+" Hz":std::to_string(s.hz/1000)+" kHz";
                line(tr("Sample rate"),hz+" · "+(s.channels==2?tr("Stereo"):std::to_string(s.channels)+" ch"));
                line(tr("Audio bitrate"),std::to_string(uint64_t(s.hz)*s.bits*s.channels/1000)+" kbps");
            }
        }
    }
public:
    RecordDetails(hist::Recording& rec,bool& reload):entry(rec),refresh(reload) {}
    tsl::elm::Element *createUI() override {
        auto frame=new Frame(tr("Video details"),entry.duplicate?tr("Duplicate part · Listed separately"):"");
        auto list=new List();
        const bool multi=entry.parts.size()>1;
        if(entry.interrupted()) {
            recover=new AutoRow<SettingItem>(tr("Recover a copy"));
            recover->setClickListener([this](u64 buttons) {
                if(!(buttons&HidNpadButton_A)) return false;
                startRepair();
                return true;
            });
            list->addItem(recover);
        }
        list->addItem(new tsl::elm::CustomDrawer([this](Renderer *r,s32 x,s32 y,s32 w,s32){draw(r,x,y,w);}),
                      recover?(multi?168:137):(multi?392:365));
        list->addItem(new Heading(multi?tr("Segment files"):tr("Filename")));
        for(const auto& f:entry.parts)
            list->addItem(new AutoRow<tsl::elm::MiniListItem,true>(f.name,multi?sizeText(f.bytes):""));
        frame->setContent(list);
        return frame;
    }
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        if(!repair) return false;
        if((down&HidNpadButton_B) || ult::simulatedBack.exchange(false)) {
            repair.reset();
            recover->setValue("");
            return true;
        }
        return false;
    }
    void update() override {
        scan.step(entry);
        if(repair) recoverStep();
        else if(!recover) inspectPart(entry);
    }
};
