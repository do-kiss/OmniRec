// A fixed header and one viewport keep the flight destination visible
// independently of the selected recording's scroll position.
class History : public tsl::Gui {
    using Hold=hist::DeleteHold;
    using Timeline=hist::Timeline;
    static constexpr int Header=116,Row=Timeline::Row,Band=Timeline::Band;
    Timeline timeline;
    hist::Selection marks;
    std::array<size_t,Timeline::MaxFlights> flights{};
    size_t flightCount=0;
    bool painting=false,refreshCopies=false;
    hist::Catalog catalog;
    Hold hold;
    DurationScan scan;
    size_t selected=0,scrollRow=0;
    unsigned shown=showCount;
    u64 repeatAt=0,noticeEnd=0;
    const char* notice="";
    std::string writer;
    u64 nextWriterCheck=0;
    hist::CatalogRetry retry;
    bool writerBusy=false,dragBar=false;
    int grab=0;
    bool readable=false,dragged=false,prevA=false,prevZR=false;
    bool showNames=true,rightTime=false;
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
    void reload(bool automatic=false) {
        if(!automatic) retry={};
        std::string previous;
        if(selected<catalog.entries.size()) {
            auto& key=catalog.entries[selected].key;
            if(automatic) previous=key;
            else previous=std::move(key);
        }
        scrollStart=ms();
        scan.release();
        // Only a retry can keep the old view on an incomplete directory read.
        if(!automatic) catalog={};
        marks.clear(); painting=dragBar=false;
        // Observe the writer before scanning so a save finishing during the scan
        // is still visible as a transition on the next status check.
        bool busy=false;
        std::string current;
        const bool known=readWriter(current,busy);
        if(known) { writer=current; writerBusy=busy; }
        const bool writing=known && !writer.empty();
        loadTime=ms();
        hist::Catalog fresh;
        const bool ok=loadCatalog(fresh,writing,catalog);
        if(ok) fresh.exclude(writer);
        const bool partial=!ok || fresh.incomplete;
        // No saved rows is a normal result while writing. The writer transition
        // refreshes the view even if a closed part was already visible on disk.
        const bool empty=fresh.entries.empty();
        retry.schedule(ms(),empty && !writing,partial && (!writing || !ok || empty));
        nextWriterCheck=ms()+750;
        if(automatic && partial && fresh.entries.size()<catalog.entries.size()) return;
        readable=ok;
        catalog=ok?std::move(fresh):hist::Catalog{};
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
    void switchLine(bool right) {
        if(hold.phase!=Hold::Idle) return;
        // Viewing another column still works during a recording. Busy changes
        // live only in this page and are never queued for a later save.
        u32 rc=0;
        if(!sendSettings(omnirec::ini::historyRequest(right,right?!rightTime:!showNames),rc) || (rc && rc!=1)) {
            alert(tr("Cannot save display mode"));
            return;
        }
        if(right) rightTime=!rightTime; else showNames=!showNames;
        scrollStart=ms();
        scan.reset();
        noticeEnd=0;
    }
    void openSelected() {
        scan.release();
        if(hold.phase==Hold::Idle && selected<catalog.entries.size())
            tsl::changeTo<RecordDetails>(catalog.entries[selected],refreshCopies);
    }
    void prepareFlight() {
        scan.release();
        flightCount=0;
        // Render visible targets plus the nearest marked row beyond each edge.
        // The deletion set stays independent of the animation.
        if(!marks.count) { flights[flightCount++]=selected; return; }
        const auto first=timeline.first();
        for(size_t i=first;i>0;--i) {
            if(marks.marked(i-1)) { flights[flightCount++]=i-1; break; }
        }
        for(size_t i=first;i<catalog.entries.size() && flightCount<flights.size();++i) {
            if(!marks.marked(i)) continue;
            flights[flightCount++]=i;
            if(timeline.y(i)>=Timeline::Height) break;
        }
    }
    void confirm() {
        scan.release();
        using Check=hist::DeleteCheck;
        auto fs=fsdevGetDeviceFileSystem("sdmc");
        // Release all validation scratch before any alert, reload or unlink.
        const auto status=fs?verifyDeletion(catalog,marks,selected):Check::ReadError;
        if(status==Check::Changed) {
            hold={}; reload(); alert(tr("File changed · List refreshed")); return;
        }
        if(status!=Check::Valid) {
            alert(status==Check::LowMemory?tr("Low memory · Not deleted"):tr("SD read error · Not deleted"));
            hold.cancel(ms()); return;
        }
        // Recheck the live writer after scanning, before deleting even one part.
        bool duplicates=false;
        for(size_t i=0;i<catalog.entries.size();++i) {
            if(!marks.target(i,selected)) continue;
            const auto& entry=catalog.entries[i];
            duplicates|=entry.duplicate;
            if(const char* reason=deletionBlock(entry)) {
                alert(reason); hold.cancel(ms()); return;
            }
        }
        size_t removed=0;
        for(size_t i=0;i<catalog.entries.size();++i) {
            if(!marks.target(i,selected)) continue;
            for(const auto& part:catalog.entries[i].parts) {
                char path[FS_MAX_PATH];
                if(!fixedRecordPath(part.name,path) || R_FAILED(fsFsDeleteFile(fs,path))) {
                    hold={}; reload();
                    alert(removed?tr("Some parts were not deleted"):tr("Delete failed · File kept"));
                    return;
                }
                ++removed;
            }
        }
        // Compact once, retaining each survivor's original position across date groups.
        scrollStart=ms();
        size_t keep=0,focus=0;
        auto& rows=catalog.entries;
        for(size_t i=0;i<rows.size();++i) {
            if(marks.target(i,selected)) { catalog.bytes-=rows[i].bytes; continue; }
            if(i<selected) ++focus;
            rows[i].slide=std::clamp(timeline.y(i),-Row,Timeline::Height);
            if(i!=keep) rows[keep]=std::move(rows[i]);
            ++keep;
        }
        rows.resize(keep);
        selected=focus;
        marks.clear();
        timeline.build(rows);
        clamp();
        for(size_t i=0;i<keep;++i) rows[i].slide-=timeline.y(i);
        if(duplicates) reload();
        hold.deleted(ms()); alert(tr("Recording deleted"),false);
    }
    struct Body : tsl::elm::Element {
        History& owner;
        explicit Body(History& h):owner(h) {}
        // Extend the touch bounds into Ultrahand's scrollbar gutter only.
        static constexpr int Gutter=40;
        void layout(u16 parentX,u16,u16 parentWidth,u16) override {
            setBoundaries(getX(),getY(),parentX+parentWidth-getX()-10,getHeight());
        }
        void draw(Renderer *r) override { owner.drawPage(r,getX(),getY(),getWidth()-Gutter); }
        Element *requestFocus(Element*,tsl::FocusDirection) override { return this; }
        void drawHighlight(Renderer*) override {}
        void drawFocusBackground(Renderer*) override {}
        bool onTouch(tsl::elm::TouchEvent e,s32 x,s32 y,s32,s32,s32,s32) override {
            return owner.touch(e,y-getY(),x-getX()>=getWidth()-Gutter);
        }
    };
    bool touch(tsl::elm::TouchEvent e,int y,bool onBar) {
        using T=tsl::elm::TouchEvent;
        if(hold.phase!=Hold::Idle) { dragged=true; return true; }
        const int trackY=y-Header-Band;
        if(e==T::Touch) {
            touchY=y;
            dragBar=timeline.limit && onBar && trackY>=0 && trackY<Timeline::Track;
            dragged=dragBar;
            const int offset=trackY-timeline.thumbOffset();
            grab=offset>=0 && offset<timeline.thumbHeight()?offset:timeline.thumbHeight()/2;
        }
        if(dragBar) {
            if(e==T::Release) dragBar=false;
            else {
                timeline.dragThumb(trackY-grab);
                selected=timeline.first();
            }
            return true;
        }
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
        const auto total=formatLabel("Count: {n}",std::to_string(catalog.entries.size()));
        if(marks.count) {
            const auto chosen=formatLabel("Selected: {n}",std::to_string(marks.count));
            const auto line=layout::row(r,total,chosen,w-85,19,19);
            lineAt(line.left,15,49,ColorText,loadTime);
            lineAt(line.right,bin-32-line.right.width,49,marks.all(catalog.entries.size())?errorInk():moving?coral:ColorHighlight,loadTime);
        } else bounded(total,15,49,w-85,19,ColorText);
        bounded(formatLabel("Used: {n}",amount(catalog.bytes)),15,75,w-85,19,ColorText);
        // Lid lifts while a recording approaches the open bin.
        const int lid=27-int((burst?0.f:t)*9);
        rect(bin-20,lid,40,4,color); rect(bin-7,lid-5,14,4,color);
        rect(bin-16,34,3,28,color); rect(bin+13,34,3,28,color); rect(bin-16,62,32,3,color);
        for(int d:{-6,0,6}) rect(bin+d-1,39,2,18,color);
        const bool notifying=now<noticeEnd;
        if(notifying || !catalog.entries.empty()) {
            const bool active=moving && hold.phase!=Hold::Returning;
            const std::string index=catalog.entries.empty()?"":std::to_string(selected+1)+"/"+std::to_string(catalog.entries.size());
            const char* hint=notifying?notice:!active?tr("Hold  to delete"):
                hold.phase==Hold::Ready?tr("Hold  + press  to delete"):tr("Release  to cancel");
            const bool error=notifying && noticeError;
            const int room=w-32-(error?10:0);
            const auto line=layout::row(r,index,hint,room,16,17);
            lineAt(line.left,15,102,ColorDescription,loadTime);
            const auto& right=line.right;
            if(notifying) noticeEnd=noticeStart+std::max<u64>(2900,1900+layout::scrollMs(right.overflow));
            const int dx=error?shake(now-noticeStart):0;
            lineAt(right,w-16-right.width+dx,102,error?errorInk():active?coral:ColorDescription,
                   notifying?noticeStart:active?hold.since:loadTime);
        }
        rect(0,115,w,1,ColorDescription);
        if(catalog.entries.empty()) {
            const bool loading=retry.due && retry.attempts<=2;
            const bool error=!loading && (!readable || catalog.incomplete);
            bounded(loading?tr("Reading…"):!readable?tr("Cannot read recording folder"):
                    catalog.incomplete?tr("Unreadable"):tr("No recordings yet"),
                    15+(error?shake(now-loadTime):0),175,w-32,21,error?errorInk():ColorDescription);
        }
        if(timeline.limit) {
            r->drawRoundedRect(x+w+21,y+Header+Band+timeline.thumbOffset(),5,timeline.thumbHeight(),2,
                               Renderer::a(dragBar?ColorHighlight:tsl::scrollBarColor));
        }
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
            if(burst) top+=int(catalog.entries[i].slide*(1-Hold::ease(float(now-hold.since)/430.f)));
            if(i!=pinned && timeline.header(i)) day(i,top-Band);
            if(moving && marks.target(i,selected)) continue;
            const auto& rec=catalog.entries[i];
            if(i==selected) {
                r->drawRoundedRect(x,y+top,w,Row-3,8,Renderer::a(ColorHighlight));
                r->drawRoundedRect(x+3,y+top+3,w-6,Row-9,6,Renderer::a(tsl::Color(2,3,3,15)));
            }
            const auto size=rightTime?lengthText(rec):sizeText(rec.bytes);
            const int inset=marks.marked(i)?26:0;
            if(inset) {
                r->drawLine(x+14,y+top+22,x+20,y+top+28,Renderer::a(ColorHighlight));
                r->drawLine(x+20,y+top+28,x+32,y+top+14,Renderer::a(ColorHighlight));
            }
            const bool badge=rec.interrupted() || rec.parts.size()>1 || rec.duplicate;
            const std::string badgeText=rec.interrupted()?tr("Interrupted"):rec.duplicate?tr("Copy"):tr("Split");
            const auto tag=layout::fit(r,badgeText,w/4,15);
            const int bw=std::max(46,tag.width+14);
            const auto line=layout::row(r,rangeText(rec),size,w-32-inset-(badge?bw+10:0),17,19);
            const int sx=w-16-line.right.width;
            const int bx=sx-bw-10;
            lineAt(line.left,15+inset,top+28,ColorDescription,loadTime);
            lineAt(line.right,sx,top+28,rightTime && rec.length==tr("Unreadable")?errorInk():ColorHighlight,loadTime);
            if(badge) {
                r->drawRoundedRect(x+bx,y+top+9,bw,25,6,Renderer::a(tsl::Color(3,5,5,15)));
                lineAt(tag,bx+(bw-tag.width)/2,top+27,rec.interrupted()?errorInk():tsl::Color(12,15,14,15),loadTime);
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
        if(moving) r->enableScissoring(x,y,w,Header+Timeline::Height);
        if(moving) for(size_t j=0;j<flightCount;++j) {
            const auto i=flights[j];
            const auto card=Hold::card(timeline.y(i),w,t);
            const int origin=Header+card.center;
            const float fan=flightCount>1?float(j)/(flightCount-1)-.5f:0.f;
            const int cx=int(w*.5f+(bin-w*.5f)*t-(94+160*fan)*t*(1-t));
            const int cy=int(origin+(46-origin)*t-132*t*(1-t));
            const int width=card.width,h=card.height;
            r->drawRoundedRect(x+cx-width/2,y+cy-h/2,width,h,5,Renderer::a(t>.75f?coral:ColorHighlight));
            if(width>52) r->drawRoundedRect(x+cx-width/2+2,y+cy-h/2+2,width-4,h-4,4,Renderer::a(tsl::Color(2,3,3,15)));
            const auto& rec=catalog.entries[i];
            int left=cx-width/2+12;
            if(width>265) {
                const auto size=rightTime?lengthText(rec):sizeText(rec.bytes);
                const auto line=layout::row(r,rangeText(rec),size,width-24,15,16,8);
                lineAt(line.left,left,cy-9,ColorDescription,scrollStart);
                lineAt(line.right,left+width-24-line.right.width,cy-9,ColorHighlight,scrollStart);
                if(showNames) lineAt(layout::fit(r,rec.firstName(),width-24,16,16),left,cy+17,ColorText,scrollStart);
                else bounded(lengthText(rec),left,cy+17,width-24,20,ColorText);
            } else if(width>115) {
                lineAt(layout::fit(r,showNames?rec.firstName():lengthText(rec),width-24,16,16),left,cy+5,ColorText,scrollStart);
            }
            else if(width>52) rect(cx-width/4,cy-1,width/2,3,coral);
        }
        if(moving) r->disableScissoring();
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
        if(!omnirec::ini::loadHistory(showNames,rightTime)) alert(tr("Cannot read display mode"));
        auto frame=new RecorderFrame(this,true);
        frame->historyRightTime=&rightTime;
        setPageHeader(frame,tr("Recordings"));
        reload();
        frame->setContent(new Body(*this));
        return frame;
    }
    void update() override {
        if(refreshCopies || shown!=showCount) {
            refreshCopies=false;
            shown=showCount; hold={}; repeatAt=0; dragged=true; reload();
        }
        // Both triggers belong to this viewport. Do not leak skips into other lists.
        ::skipUp.store(false);
        ::skipDown.store(false);
        // Consume the first two touch slots before Ultrahand synthesizes B/A.
        if(ult::simulatedBack.exchange(false) && hold.phase==Hold::Idle) marks.paint(selected,catalog.entries,true);

        if(ult::simulatedSelect.exchange(false) && hold.phase==Hold::Idle) switchLine(true);
        hold.tick(ms());
        // Freeze the list while marked. Confirmation rechecks the live writer and files.
        const bool canRefresh=hold.phase==Hold::Idle && !marks.count && !painting && !dragBar;
        if(canRefresh && retry.ready(ms())) {
            reload(true);
        } else if(canRefresh && ms()>=nextWriterCheck) {
            nextWriterCheck=ms()+750;
            std::string current;
            bool busy=false;
            if(readWriter(current,busy)) {
                if(current!=writer || (writerBusy && !busy)) reload();
                else writerBusy=busy;
            }
        }
        if(hold.phase!=Hold::Idle || (showNames && !rightTime)) return;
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
        if(!zr && (down&KEY_LEFT) && !(held&~u64(KEY_LEFT)&ALL_KEYS_MASK)) {
            tsl::goBack();
            return true;
        }
        if(!zr && (down&HidNpadButton_Y)) {
            painting=false;
            marks.toggleAll(catalog.entries);
            return true;
        }
        if(!zr && (down&HidNpadButton_B) && marks.count) {
            marks.clear(); painting=false; return true;
        }
        if(!zr && (down&(HidNpadButton_L|HidNpadButton_R))) {
            switchLine(down&HidNpadButton_R);
            return true;
        }
        if(!(held&HidNpadButton_ZL)) painting=false;
        if(!zr && (down&HidNpadButton_ZL)) {
            marks.paint(selected,catalog.entries,true);
            painting=true; noticeEnd=0;
        }
        if(catalog.entries.empty()) return false;
        if(freshZR && !(held&HidNpadButton_A)) {
            timeline.reveal(selected);
            painting=false; prepareFlight();
            hold.begin(now); noticeEnd=0; dragged=true; return true;
        }
        if(zr) return true;
        if(tapped || (down&HidNpadButton_A)) { openSelected(); return true; }
        const u64 up=HidNpadButton_Up|HidNpadButton_StickLUp|HidNpadButton_StickRUp;
        const u64 dn=HidNpadButton_Down|HidNpadButton_StickLDown|HidNpadButton_StickRDown;
        if((held|down)&(up|dn)) {
            if((down&(up|dn)) || now>=repeatAt) {
                if((held|down)&up) { if(selected) --selected; }
                else if(selected+1<catalog.entries.size()) ++selected;
                clamp();
                if(painting) marks.paint(selected,catalog.entries,false);
                repeatAt=now+((down&(up|dn))?360:110);
            }
            return true;
        }
        return painting;
    }
};
