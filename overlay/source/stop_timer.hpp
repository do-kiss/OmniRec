#pragma once
// This page owns the draft, input repeat and animation. It needs no private
// surface or worker thread. Controller and touch use the same picker.
class TimerPage : public tsl::Gui {
    using Picks=omnirec::timer::QuickPicks;
    static constexpr int Mid=198,Spacing=61,QuickY=360,QuickH=45,Gap=7;
    static constexpr int CustomY=QuickY+QuickH+10,CustomH=70;
    omnirec::timer::Picker picker;
    Picks stored;
    unsigned limit=0;
    bool readOnly=false;
    std::function<void(unsigned)> changed;
    std::string chips[Picks::Count],quickTitle;
    std::string times[Picks::Custom];
    uint16_t rendered[Picks::Custom]{};
    const char* error=nullptr;
    u64 errorAt=0;
    unsigned shown=showCount;
    int touchStart=0,touchAnchor=0,chip=-1;
    bool dragging=false,wheel=false;

    void fail(const char *message) { error=message; errorAt=uiTime(); }
    void setReadOnly(bool locked) {
        if(readOnly==locked) return;
        readOnly=locked;
        // Discard unsaved edits and in-flight touches when a shortcut starts
        // recording. The last picker selection can differ from the armed time.
        picker=omnirec::timer::Picker(stored);
        if(locked && (picker.seconds()!=limit || stored.selected==Picks::None)) {
            picker.picks.selected=Picks::None;
            picker.set(limit);
        }
        wheel=dragging=false;
        chip=-1;
        error=nullptr;
    }
    void syncMode() {
        const auto scene=packet&15;
        setReadOnly(scene==1 || scene==3 || scene==4 || scene==5 || scene>=11);
    }
    bool denyEdit() {
        if(!readOnly) return false;
        wheel=dragging=false;
        chip=-1;
        if((packet&15)==5) fail(tr("Wait for recording and saving to finish"));
        else warnIfRecording(1);
        return true;
    }
    bool writeSetting(u64 request) {
        u32 rc=0;
        if(sendSettings(request,rc) && !rc) return true;
        // The recorder can become busy between the last heartbeat and IPC.
        if(warnIfRecording(rc)) setReadOnly(true);
        else fail(tr("Settings not saved"));
        return false;
    }
    // Coalesce a held direction or drag into one settings request. Quick
    // picks are independent of the armed limit until A or Y confirms it.
    bool flushPicks() {
        syncMode();
        picker.saveAfter=0;
        if(readOnly || stored==picker.picks) return true;
        if(!writeSetting(omnirec::timer::picksRequest(picker.picks))) return false;
        stored=picker.picks;
        return true;
    }
    void commit(bool disable) {
        if(denyEdit()) return;
        const unsigned seconds=disable?0:picker.seconds();
        if(!disable && !seconds) { fail(tr("Set at least 1 second")); return; }
        if(!flushPicks()) return;
        if(!writeSetting(omnirec::timer::request(seconds))) return;
        changed(seconds);
        triggerSettingsFeedback();
        tsl::goBack();
    }
    static std::string digits(int n) {
        char out[]={char('0'+n/10),char('0'+n%10),0};
        return out;
    }
    static int neighbor(unsigned c,int value,int delta) {
        const int n=value+delta;
        if(c==0) return n>=0 && n<=int(omnirec::timer::MaxHours)?n:-1;
        return (n+60)%60;
    }
    static tsl::Color fade(tsl::Color color,unsigned alpha) {
        // Ultrahand can force opacity during capture. Apply the picker's
        // local tint after that step so a highlight never hides its label.
        color.a=std::min<unsigned>(Renderer::a(color).a,alpha);
        return color;
    }
    // Incoming and outgoing digits occupy adjacent slots even when X jumps
    // over many values. Render only the visible rows using three font sizes.
    void drawColumn(Renderer *r,int cx,int cy,unsigned c,float progress) {
        using namespace tsl::style::color;
        const bool selected=c==picker.column;
        const auto ink=selected?ColorHighlight:ColorText;
        auto draw=[&](int n,float row) {
            const float distance=std::abs(row);
            if(n<0 || distance>=1.55f) return;
            const int font=distance<.25f?40:distance<.70f?32:25;
            const int y=cy+int(std::lround(row*Spacing));
            const auto label=digits(n);
            auto color=distance<.5f?ink:ColorDescription;
            const unsigned alpha=distance<=1.f?unsigned(15.f-5.f*distance):
                unsigned(10.f*(1.55f-distance)/.55f);
            r->drawString(label,false,cx-layout::width(r,label,font)/2,
                r->getVerticalCenterBaseline(y-26,52,font),font,fade(color,alpha));
        };
        const int n=picker.number[c];
        if(picker.fixed(c)) {
            const int font=40;
            r->drawString("00",false,cx-layout::width(r,"00",font)/2,
                r->getVerticalCenterBaseline(cy-26,52,font),font,fade(ColorDescription,10));
        } else if(progress>=1.f || n==int(picker.before[c])) {
            draw(neighbor(c,n,1),-1);
            draw(n,0);
            draw(neighbor(c,n,-1),1);
        } else {
            const int sign=picker.direction;
            const int old=picker.before[c];
            draw(neighbor(c,old,-sign),sign*(1.f+progress));
            draw(old,sign*progress);
            draw(n,sign*(progress-1.f));
            draw(neighbor(c,n,sign),sign*(progress-2.f));
        }
        if(!selected || picker.fixed(c)) return;
        for(int d:{-1,1}) {
            if(neighbor(c,n,-d)<0) continue;
            const int y=cy+d*92;
            const auto edge=fade(ink,13);
            for(int i=0;i<2;++i) {
                r->drawLine(cx-6,y+i,cx,y+4*d+i,edge);
                r->drawLine(cx,y+4*d+i,cx+6,y+i,edge);
            }
        }
    }
    struct ChipRect { int left,top,width,height; };
    static ChipRect chipRect(int i,int w) {
        const bool custom=i>=int(Picks::Fixed);
        const int col=custom?i-int(Picks::Fixed):i,count=custom?Picks::Custom:Picks::Fixed;
        const int a=col*(w+Gap)/count,b=(col+1)*(w+Gap)/count-Gap;
        return {a,custom?CustomY:QuickY,b-a,custom?CustomH:QuickH};
    }
    void draw(Renderer* r,int x,int y,int w) {
        using namespace tsl::style::color;
        const auto now=uiTime();
        const auto accent=ColorHighlight;
        auto heading=[&](int baseline,const std::string& label) {
            r->drawRect(x+7,y+baseline-17,4,22,Renderer::a(tsl::headerSeparatorColor));
            paintLine(r,layout::fit(r,label,w-30,16,14),x+21,y+baseline,Renderer::a(tsl::headerTextColor));
        };
        auto center=[&](const std::string& text,int cx,int cy,int room,int font,tsl::Color color) {
            const auto line=layout::fit(r,text,room,font,12);
            paintLine(r,line,cx-line.width/2,r->getVerticalCenterBaseline(cy-20,40,line.font),
                      Renderer::a(color));
        };
        heading(37,tr("Recording duration"));
        r->drawRoundedRect(x+3,y+Mid-35,w-6,70,17,fade(ColorDescription,3));
        const int selected=x+(2*picker.column+1)*w/6;
        r->drawRoundedRect(selected-44,y+Mid-29,88,58,13,fade(accent,2));
        const auto progress=picker.progress(now);
        const char *units[]={tr("Hours"),tr("Minutes"),tr("Seconds")};
        for(unsigned col=0;col<3;++col) {
            const int cx=x+(2*col+1)*w/6;
            center(units[col],cx,y+69,w/3-12,18,col==picker.column?accent:ColorDescription);
            drawColumn(r,cx,y+Mid,col,progress);
            if(col) center(":",x+int(col)*w/3,y+Mid-2,18,29,ColorDescription);
        }
        heading(337,quickTitle);
        for(unsigned i=0;i<Picks::Count;++i) {
            const auto rect=chipRect(i,w);
            const int cx=x+rect.left+rect.width/2,cy=y+rect.top+rect.height/2;
            const bool on=picker.picks.selected==i;
            r->drawRoundedRect(x+rect.left,y+rect.top,rect.width,rect.height,12,
                               fade(on?accent:ColorDescription,on?4:2));
            if(i<Picks::Fixed) {
                center(chips[i],cx,cy,rect.width-8,17,on?accent:ColorText);
                continue;
            }
            center(chips[i],cx,cy-14,rect.width-8,16,on?accent:ColorDescription);
            const unsigned slot=i-Picks::Fixed,seconds=picker.value(i);
            if(rendered[slot]!=seconds) {
                rendered[slot]=seconds;
                times[slot]=duration(seconds);
            }
            center(times[slot],cx,cy+12,rect.width-8,22,on?accent:ColorText);
        }
        if(error && now-errorAt<3500) {
            const auto line=layout::fit(r,error,w-24,17,14);
            paintLine(r,line,x+(w-line.width)/2+shake(now-errorAt),y+519,Renderer::a(errorInk()),errorAt);
        }
    }
    bool touch(tsl::elm::TouchEvent event,int x,int y,int w) {
        using T=tsl::elm::TouchEvent;
        syncMode();
        auto chipAt=[&]() {
            for(int i=0;i<int(Picks::Count);++i) {
                const auto rect=chipRect(i,w);
                if(x>=rect.left && x<rect.left+rect.width && y>=rect.top && y<rect.top+rect.height) return i;
            }
            return -1;
        };
        if(event==T::Touch) {
            picker.release();
            chip=chipAt();
            dragging=false;
            const unsigned col=std::clamp(x*3/w,0,2);
            wheel=y>=55 && y<=Mid+110 && !picker.fixed(col);
            if(wheel) picker.focus(col);
            touchAnchor=touchStart=y;
        }
        if(wheel) {
            const int delta=y-touchAnchor;
            if(std::abs(delta)>=38) {
                if(denyEdit()) return true;
                dragging=true;
                picker.step(delta>0?1:-1,uiTime(),95);
                touchAnchor=y;
            }
            if(event==T::Release && !dragging && touchStart>=Mid-110 && std::abs(touchStart-Mid)>35) {
                if(denyEdit()) return true;
                picker.step(touchStart<Mid?1:-1,uiTime());
            }
        }
        if(event==T::Release) {
            if(chip>=0 && chipAt()==chip) {
                if(denyEdit()) return true;
                picker.preset(chip,uiTime());
            }
            wheel=false; chip=-1;
        }
        error=nullptr;
        return true;
    }
    struct Body : tsl::elm::Element {
        TimerPage& page;
        explicit Body(TimerPage& p):page(p){}
        void layout(u16 parentX,u16,u16 parentW,u16) override {
            setBoundaries(parentX+35,getY(),parentW-70,getHeight());
        }
        Element* requestFocus(Element*,tsl::FocusDirection) override {
            // This page has no list to consume Ultrahand's shoulder jumps.
            ::jumpToTop.store(false); ::jumpToBottom.store(false);
            ::skipUp.store(false); ::skipDown.store(false);
            return this;
        }
        void drawHighlight(Renderer*) override {}
        void drawFocusBackground(Renderer*) override {}
        void draw(Renderer *r) override { page.draw(r,getX(),getY(),getWidth()); }
        bool onTouch(tsl::elm::TouchEvent e,s32 x,s32 y,s32,s32,s32,s32) override {
            return page.touch(e,x-getX(),y-getY(),getWidth());
        }
    };
public:
    TimerPage(Picks initial,unsigned seconds,std::function<void(unsigned)> onSave):
        picker(initial),stored(initial),limit(seconds),changed(std::move(onSave)) {
        syncMode();
        for(unsigned i=0;i<Picks::Fixed;++i)
            chips[i]=formatLabel("{n} min",std::to_string(Picks::minutes[i]));
        for(unsigned i=0;i<Picks::Custom;++i)
            chips[Picks::Fixed+i]=formatLabel("Custom {n}",std::to_string(i+1));
        quickTitle=std::string(tr("Quick pick"))+"   "+tr("Cycle");
    }
    ~TimerPage() override {
        if(picker.saveAfter) flushPicks();
    }
    void update() override {
        syncMode();
        if(picker.saveAfter && (ult::isHidden.load() ||
           (!wheel && !picker.held && uiTime()>=picker.saveAfter))) flushPicks();
    }
    tsl::elm::Element* createUI() override {
        auto frame=new RecorderFrame(this);
        frame->timerControls=true;
        setPageHeader(frame,tr("Stop timer"));
        frame->setContent(new Body(*this));
        return frame;
    }
    bool handleInput(u64 down,u64 held,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        syncMode();
        if(shown!=showCount) { shown=showCount; picker.release(); }
        const bool off=ult::simulatedNextPage.exchange(false) || (down&HidNpadButton_Y);
        if(down&HidNpadButton_B) {
            // If saving failed, show the error once and let a second B leave.
            if(!picker.saveAfter || flushPicks() || readOnly) tsl::goBack();
            return true;
        }
        if(off || (down&HidNpadButton_A)) {
            picker.release();
            commit(off);
            return true;
        }
        if((down&(HidNpadButton_X|KEY_UP|KEY_DOWN)) && denyEdit()) return true;
        if(down&HidNpadButton_X) { picker.cycle(uiTime()); error=nullptr; return true; }
        if(down&(KEY_LEFT|KEY_RIGHT)) {
            picker.focus((picker.column+((down&KEY_LEFT)?2:1))%3);
            return true;
        }
        const auto input=down|held;
        const bool up=input&KEY_UP,lower=input&KEY_DOWN;
        if(picker.repeat(up==lower?0:up?1:-1,down&(KEY_UP|KEY_DOWN),uiTime())) error=nullptr;
        return true;
    }
};
