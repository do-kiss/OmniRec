// Only one small tail read per frame. The history and details share the result.
class DurationScan {
    static constexpr size_t Chunk=16384;
    std::unique_ptr<unsigned char[]> buf;
    size_t part=0;
    u64 scanned=0,totalMs=0;
    FsFile file{};
    bool opened=false;
    hist::Recording *target=nullptr;
    void closeFile() { if(opened) fsFileClose(&file); opened=false; }
public:
    ~DurationScan() { closeFile(); }
    void reset() { closeFile(); target=nullptr; part=0; scanned=totalMs=0; }
    void step(hist::Recording& rec) {
        if(!rec.length.empty()) return;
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
        if(!buf) buf=std::make_unique<unsigned char[]>(Chunk+25);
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
class RecordDetails : public tsl::Gui {
    hist::Recording& entry;
    u64 errorSince=0;
    DurationScan scan;
    void draw(Renderer *r,int x,int y,int w) {
        using namespace tsl::style::color;
        int baseline=y+34;
        auto line=[&](const char *label,const std::string& value,bool highlight=false) {

            const auto pair=layout::row(r,label,value,w-32,19,highlight?23:19);
            paintLine(r,pair.left,x+16,baseline,Renderer::a(ColorDescription));
            const bool error=value==tr("Unreadable");
            if(error && !errorSince) errorSince=uiTime();
            paintLine(r,pair.right,x+w-16-pair.right.width+(error?shake(uiTime()-errorSince):0),baseline,
                      Renderer::a(error?errorInk():highlight?ColorHighlight:ColorText));
            baseline+=47;
        };
        auto display=[](const std::string& stamp) {
            return stamp.empty()?std::string(tr("Unknown")):stamp.substr(0,10)+"  "+stamp.substr(11,8);
        };
        line(tr("Video length"),lengthText(entry),true);
        line(tr("File size"),sizeText(entry.bytes));
        line(tr("Start time"),display(entry.started));
        line(tr("End time"),display(entry.ended));
        if(entry.parts.size()>1) line(tr("Parts"),std::to_string(entry.parts.size()));
    }
public:
    explicit RecordDetails(hist::Recording& rec):entry(rec) {}
    tsl::elm::Element *createUI() override {
        auto frame=new Frame(tr("Video details"),entry.duplicate?tr("Duplicate part · Listed separately"):"");
        auto list=new List();
        const bool multi=entry.parts.size()>1;
        list->addItem(new tsl::elm::CustomDrawer([this](Renderer *r,s32 x,s32 y,s32 w,s32){draw(r,x,y,w);}),multi?244:197);
        list->addItem(new Heading(multi?tr("Segment files"):tr("Filename")));
        // ListItem reserves the value column and clips its focused marquee.
        for(const auto& f:entry.parts) list->addItem(new AutoRow<Item,true>(f.name,multi?sizeText(f.bytes):""));
        frame->setContent(list);
        return frame;
    }
    void update() override { scan.step(entry); }
};
