// A fixed header and one viewport keep the flight destination visible
// independently of the selected recording's scroll position.
class History : public tsl::Gui {
    using Hold=hist::DeleteHold;
    using Timeline=hist::Timeline;
    static constexpr int Header=116,Row=Timeline::Row,Band=Timeline::Band;
    Timeline timeline;
    int collapsed=0,scrollBack=0;
    hist::Catalog catalog;
    Hold hold;
    DurationScan scan;
    size_t selected=0,erased=0,scrollRow=0;
    unsigned shown=showCount;
    u64 repeatAt=0,noticeEnd=0;
    std::string notice,writer;
    u64 nextWriterCheck=0;
    bool readable=false,dragged=false,prevA=false,prevZR=false;
    bool showNames=false;
    bool noticeError=false;
    u64 noticeStart=0,loadTime=0;
    u64 scrollStart=0,lastReadError=0;
    int touchY=0;
    static u64 ms() { return armTicksToNs(armGetSystemTick())/1000000; }
    static std::string amount(u64 n) {
        char s[40];
        snprintf(s,sizeof s,"%.2f GiB",double(n)/1073741824.);
        return s;
    }
    void clamp() {
        const auto n=catalog.entries.size();
        selected=std::min(selected,n?n-1:0);
        timeline.reveal(selected);
    }
    void reload() {
        const auto previous=selected<catalog.entries.size()?catalog.entries[selected].key:std::string{};
        scrollStart=ms();
        scan.reset();
        catalog=hist::Catalog{};
        loadTime=ms();
        readable=loadCatalog(catalog);
        bool busy=false;
        std::string current;
        if(readWriter(current,busy)) writer=current;
        catalog.exclude(writer);
        nextWriterCheck=ms()+750;
        if(!previous.empty()) {
            const auto it=std::find_if(catalog.entries.begin(),catalog.entries.end(),
                [&](const auto& e){ return e.key==previous; });
            if(it!=catalog.entries.end()) selected=it-catalog.entries.begin();
        }
        timeline.build(catalog.entries);
        clamp();
    }
    void alert(const char *s,bool error=true) {
        notice=s;
        noticeError=error;
        noticeStart=ms();
        noticeEnd=noticeStart+2900;
    }
    void switchLine() {
        if(hold.phase!=Hold::Idle) return;
        if(!omnirec::ini::saveHistory(!showNames)) { alert(tr("Cannot save display mode")); return; }
        showNames=!showNames;
        scrollStart=ms();
        scan.reset();
        noticeEnd=0;
    }
    void openSelected() {
        scan.reset();
        if(hold.phase==Hold::Idle && selected<catalog.entries.size())
            tsl::changeTo<RecordDetails>(catalog.entries[selected]);
    }
    void confirm() {
        scan.reset();
        // Only an explicit ZR-held + fresh A after the full interval arrives here.
        const auto &entry=catalog.entries[selected];
        hist::Catalog fresh;
        auto fs=fsdevGetDeviceFileSystem("sdmc");
        if(!fs || !loadCatalog(fresh)) { alert(tr("SD read error · Not deleted")); hold.cancel(ms()); return; }
        auto it=std::find_if(fresh.entries.begin(),fresh.entries.end(),[&](const auto& r){return r.key==entry.key;});
        if(it==fresh.entries.end() || !hist::unchanged(entry,*it)) {
            reload(); hold={};
            alert(tr("File changed · List refreshed")); return;
        }
        // Check the live ID again after scanning, directly before deletion.
        if(const char* reason=deletionBlock(*it)) {
            alert(reason);
            hold.cancel(ms()); return;
        }
        size_t removed=0;
        for(const auto& part:entry.parts) {
            const std::string path=recordPath(part.name);
            if(R_FAILED(fsFsDeleteFile(fs,path.c_str()))) break;
            ++removed;
        }
        if(removed!=entry.parts.size()) {
            hold={}; reload();
            alert(removed?tr("Some parts were not deleted"):tr("Delete failed · File kept"));
            return;
        }
        if(entry.duplicate) {
            hold={}; reload(); alert(tr("File deleted"),false); return;
        }
        scrollStart=ms();
        erased=selected;
        const int previousScroll=timeline.scroll;
        const bool lastOfGroup=timeline.header(erased) &&
            (erased+1==catalog.entries.size() || timeline.header(erased+1));
        collapsed=Row+(lastOfGroup?Band:0);
        catalog.bytes-=entry.bytes;
        catalog.entries.erase(catalog.entries.begin()+selected);
        timeline.build(catalog.entries);
        clamp();
        scrollBack=previousScroll-timeline.scroll;
        hold.deleted(ms()); alert(tr("Recording deleted"),false);
    }
    struct Body : tsl::elm::Element {
        History& owner;
        explicit Body(History& h):owner(h) {}
        void layout(u16,u16,u16,u16) override {}
        void draw(Renderer *r) override { owner.drawPage(r,getX(),getY(),getWidth()); }
        Element *requestFocus(Element*,tsl::FocusDirection) override { return this; }
        void drawHighlight(Renderer*) override {}
        void drawFocusBackground(Renderer*) override {}
        bool onTouch(tsl::elm::TouchEvent e,s32,s32 y,s32,s32,s32,s32) override {
            return owner.touch(e,y-getY());
        }
    };
    bool touch(tsl::elm::TouchEvent e,int y) {
        using T=tsl::elm::TouchEvent;
        if(hold.phase!=Hold::Idle) { dragged=true; return true; }
        if(e==T::Touch) { touchY=y; dragged=false; }
        if(e==T::Scroll || e==T::Hold) {
            if(std::abs(y-touchY)>12) dragged=true;
            if(dragged && !catalog.entries.empty()) {
                timeline.scroll=std::clamp(timeline.scroll+touchY-y,0,timeline.limit);
                const auto first=timeline.first();
                if(selected<first || timeline.y(selected)+Row>Timeline::Height) selected=first;
                touchY=y;
            }
        }
        if(e==T::Release && !dragged) {
            auto i=timeline.hit(touchY-Header);
            if(i<catalog.entries.size()) { selected=i; openSelected(); }
        }
        return true;
    }
    void drawPage(Renderer *r,int x,int y,int w) {
        using namespace tsl::style::color;
        const auto now=ms();
        if(scrollRow!=selected) { scrollRow=selected; scrollStart=now; }
        const float t=hold.progress(now);
        const bool moving=hold.phase==Hold::Flying || hold.phase==Hold::Ready || hold.phase==Hold::Returning;
        const bool burst=hold.phase==Hold::Dissolving;
        const tsl::Color coral(15,6,5,15);
        auto rect=[&](int px,int py,int width,int height,tsl::Color c){
            r->drawRect(x+px,y+py,width,height,Renderer::a(c));
        };
        auto text=[&](const std::string& s,int px,int py,int size,tsl::Color c){
            r->drawString(s,false,x+px,y+py,size,Renderer::a(c));
        };
        bool inTimeline=false;
        auto lineAt=[&](const layout::Line& f,int px,int py,tsl::Color ink,u64 start=0,bool scroll=true) {
            paintLine(r,f,x+px,y+py,Renderer::a(ink),start,inTimeline?y+Header+Band:y,y+Header+Timeline::Height,scroll);
        };
        auto bounded=[&](const std::string& s,int px,int py,int room,int font,tsl::Color color) {
            const auto f=layout::fit(r,s,room,font);
            lineAt(f,px,py,color,loadTime);
        };
        const int bin=w-38;
        const auto color=moving?coral:ColorDescription;
        bounded(formatLabel("Folder: {n}",ROOT "/"),15,23,w-85,19,ColorText);
        bounded(formatLabel("Count: {n}",std::to_string(catalog.entries.size())),15,49,w-85,19,ColorText);
        bounded(formatLabel("Used: {n}",amount(catalog.bytes)),15,75,w-85,19,ColorText);
        // Lid lifts while a recording approaches the open bin.
        const int lid=27-int((burst?0.f:t)*9);
        rect(bin-20,lid,40,4,color); rect(bin-7,lid-5,14,4,color);
        rect(bin-16,34,3,28,color); rect(bin+13,34,3,28,color); rect(bin-16,62,32,3,color);
        for(int d:{-6,0,6}) rect(bin+d-1,39,2,18,color);
        if(now<noticeEnd) {
            const auto f=layout::fit(r,notice,w-32,17,17);
            noticeEnd=noticeStart+std::max<u64>(2900,1900+layout::scrollMs(f.overflow));
            const int dx=noticeError?shake(now-noticeStart):0;
            lineAt(f,w-16-f.width+dx,102,noticeError?errorInk():ColorDescription,noticeStart);
        }
        else if(!catalog.entries.empty()) {
            const bool active=moving && hold.phase!=Hold::Returning;
            std::string count=std::to_string(selected+1)+"/"+std::to_string(catalog.entries.size());
            if(active) count+=" · "+formatLabel("Files: {n}",std::to_string(catalog.entries[selected].parts.size()));
            const char* hint=!active?tr("Hold  to delete"):hold.phase==Hold::Ready?tr("Hold  + press  to delete"):tr("Release  to cancel");
            const auto line=layout::row(r,count,hint,w-32,16,17);
            lineAt(line.left,15,102,ColorDescription,loadTime);
            lineAt(line.right,w-16-line.right.width,102,active?coral:ColorDescription,active?hold.since:loadTime);
        }
        rect(0,115,w,1,ColorDescription);
        if(catalog.entries.empty()) bounded(readable?tr("No recordings yet"):tr("Cannot read recording folder"),15+(readable?0:shake(now-loadTime)),175,w-32,21,readable?ColorDescription:errorInk());
        auto day=[&](size_t i,int top) {
            rect(6,top+6,4,21,ColorHighlight);
            text(catalog.entries[i].started.empty()?tr("Unknown"):catalog.entries[i].day(),20,top+23,17,ColorText);
        };
        inTimeline=true;
        r->enableScissoring(x,y+Header+Band,w,Timeline::Height-Band);
        const auto first=timeline.first();
        const auto pinned=timeline.pinned();
        for(size_t i=first;i<catalog.entries.size() && timeline.y(i)<Timeline::Height+Band;i++) {
            int top=Header+timeline.y(i);
            if(burst) {
                const float msPassed=float(now-hold.since);
                if(i>=erased) top+=int(collapsed*(1-Hold::ease(msPassed/(scrollBack>0?325.f:430.f))));
                if(scrollBack>0) top-=int(scrollBack*(1-Hold::ease((msPassed-285.f)/255.f)));
            }
            if(i!=pinned && timeline.header(i)) day(i,top-Band);
            if(moving && i==selected) continue;
            const auto& rec=catalog.entries[i];
            if(i==selected) {
                r->drawRoundedRect(x,y+top,w,Row-3,8,Renderer::a(ColorHighlight));
                r->drawRoundedRect(x+3,y+top+3,w-6,Row-9,6,Renderer::a(tsl::Color(2,3,3,15)));
            }
            const auto size=sizeText(rec.bytes);
            const bool badge=rec.parts.size()>1 || rec.duplicate;
            const std::string badgeText=rec.duplicate?tr("Copy"):tr("Split");
            const auto tag=layout::fit(r,badgeText,w/4,15);
            const int bw=std::max(46,tag.width+14);
            const auto line=layout::row(r,rangeText(rec),size,w-32-(badge?bw+10:0),17,19);
            const int sx=w-16-line.right.width;
            const int bx=sx-bw-10;
            lineAt(line.left,15,top+28,ColorDescription,loadTime);
            lineAt(line.right,sx,top+28,ColorHighlight,loadTime);
            if(badge) {
                r->drawRoundedRect(x+bx,y+top+9,bw,25,6,Renderer::a(tsl::Color(3,5,5,15)));
                lineAt(tag,bx+(bw-tag.width)/2,top+27,tsl::Color(12,15,14,15));
            }
            if(!showNames) {
                const bool failed=rec.length==tr("Unreadable");
                bounded(lengthText(rec),15+(failed?shake(now-lastReadError):0),top+60,w-32,23,failed?errorInk():ColorText);
                continue;
            }
            const auto& name=rec.firstName();
            lineAt(layout::fit(r,name,w-32,18,18),15,top+59,ColorText,scrollStart,i==selected);
        }
        r->disableScissoring();
        inTimeline=false;
        if(!catalog.entries.empty()) day(pinned,Header);
        if(moving) {
            const int origin=Header+timeline.y(selected)+38;
            const int cx=int(w*.5f+(bin-w*.5f)*t-94*t*(1-t));
            const int cy=int(origin+(46-origin)*t-132*t*(1-t));
            const int width=int((w-18)*(1-t)+18),h=int(66*(1-t)+12);
            r->drawRoundedRect(x+cx-width/2,y+cy-h/2,width,h,5,Renderer::a(t>.75f?coral:ColorHighlight));
            if(width>52) r->drawRoundedRect(x+cx-width/2+2,y+cy-h/2+2,width-4,h-4,4,Renderer::a(tsl::Color(2,3,3,15)));
            const auto& rec=catalog.entries[selected];
            int left=cx-width/2+12;
            if(width>265) {
                const auto size=sizeText(rec.bytes);
                const int room=width-32-int(r->getTextDimensions(size,false,16).first);
                lineAt(layout::fit(r,rangeText(rec),room,15,15),left,cy-9,ColorDescription,scrollStart);
                text(size,left+room+8,cy-9,16,ColorHighlight);
                if(showNames) lineAt(layout::fit(r,rec.firstName(),width-24,16,16),left,cy+17,ColorText,scrollStart);
                else bounded(lengthText(rec),left,cy+17,width-24,20,ColorText);
            } else if(width>115) {
                lineAt(layout::fit(r,showNames?rec.firstName():lengthText(rec),width-24,16,16),left,cy+5,ColorText,scrollStart);
            }
            else if(width>52) rect(cx-width/4,cy-1,width/2,3,coral);
        }
        if(burst) {
            float p=std::min(1.f,float(now-hold.since)/Hold::burst);
            // A short flash breaks into tumbling, tapered shards.
            if(p<.16f) rect(bin-10,39,20,13,tsl::Color(15,14,11,int(15*(1-p/.16f))));
            for(int i=0;i<32;i++) {
                const float u=std::clamp((p-.018f*(i%5))*1.09f,0.f,1.f);
                const float angle=i*2.399963f, spin=angle+(i%2?1:-1)*u*5;
                const float d=(1-(1-u)*(1-u))*(24+i%7*5);
                const int px=bin+int(std::cos(angle)*d*.65f);
                const int py=46+int(std::sin(angle)*d*.76f-14*u+24*u*u);
                const float dx=std::cos(spin),dy=std::sin(spin);
                const float len=(4+i%5)*(1-u*u);
                const auto tint=Renderer::a(tsl::Color(15,i%3==0?14:6+i%5,6+i%6,int(15*(1-u*u))));
                for(int j=0;j<int(len);++j) {
                    const float h=(len-j)*.38f;
                    const float sx=px+(j-len*.5f)*dx,sy=py+(j-len*.5f)*dy;
                    r->drawLine(x+int(sx-h*dy),y+int(sy+h*dx),x+int(sx+h*dy),y+int(sy-h*dx),tint);
                }
            }
        }
    }
public:
    tsl::elm::Element *createUI() override {
        if(!omnirec::ini::loadHistory(showNames)) alert(tr("Cannot read display mode"));
        auto frame=new RecorderFrame(this,true);
        frame->showNames=&showNames;
        setPageHeader(frame,tr("Recordings"));
        reload();
        frame->setContent(new Body(*this));
        return frame;
    }
    void update() override {
        if(shown!=showCount) {
            shown=showCount; hold={}; repeatAt=0; dragged=true; reload();
        }
        // This custom viewport consumes ZL itself; do not leak a skip into the next list.
        ::skipUp.store(false);
        // Ultrahand posts footer taps after input. Consume the first slot
        // before it synthesizes B, leaving physical B unchanged.
        if(ult::simulatedBack.exchange(false)) switchLine();

        hold.tick(ms());
        if(hold.phase==Hold::Idle && ms()>=nextWriterCheck) {
            nextWriterCheck=ms()+750;
            std::string current;
            bool busy=false;
            if(readWriter(current,busy) && current!=writer) reload();
        }
        if(hold.phase!=Hold::Idle || showNames) return;
        for(size_t i=timeline.first();i<catalog.entries.size() && timeline.y(i)<Timeline::Height;i++) {
            auto& rec=catalog.entries[i];
            if(rec.length.empty()) {
                scan.step(rec);
                if(rec.length==tr("Unreadable")) lastReadError=ms();
                break;
            }
        }
    }
    bool handleInput(u64 down,u64 held,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const auto now=ms();
        const bool tapped=ult::simulatedNextPage.exchange(false);
        const bool zr=held&HidNpadButton_ZR;
        const bool freshA=!prevA && (down&held&HidNpadButton_A);
        const bool freshZR=!prevZR && zr && (down&HidNpadButton_ZR);
        prevA=held&HidNpadButton_A;
        prevZR=zr;
        if(shown!=showCount) return true;
        if(hold.phase!=Hold::Idle) {
            if((down&HidNpadButton_B) && (hold.phase==Hold::Flying || hold.phase==Hold::Ready)) hold.cancel(now);
            else if(hold.input(now,zr,freshA)) confirm();
            return true;
        }
        if(!zr && (tapped || ((down&KEY_LEFT) && !(held&~u64(KEY_LEFT)&ALL_KEYS_MASK)))) {
            tsl::goBack();
            return true;
        }
        if(!zr && (down&HidNpadButton_ZL) && !((held|down)&~u64(HidNpadButton_ZL)&ALL_KEYS_MASK)) {
            switchLine();
            return true;
        }
        if(catalog.entries.empty()) return false;
        if(freshZR && !(held&HidNpadButton_A)) {
            timeline.reveal(selected);
            hold.begin(now); noticeEnd=0; dragged=true; return true;
        }
        if(zr) return true;
        if(down&HidNpadButton_A) { openSelected(); return true; }
        const u64 up=HidNpadButton_Up|HidNpadButton_StickLUp|HidNpadButton_StickRUp;
        const u64 dn=HidNpadButton_Down|HidNpadButton_StickLDown|HidNpadButton_StickRDown;
        if((held|down)&(up|dn)) {
            if((down&(up|dn)) || now>=repeatAt) {
                if((held|down)&up) { if(selected) --selected; }
                else if(selected+1<catalog.entries.size()) ++selected;
                clamp();
                repeatAt=now+((down&(up|dn))?360:110);
            }
            return true;
        }
        return false;
    }
};
