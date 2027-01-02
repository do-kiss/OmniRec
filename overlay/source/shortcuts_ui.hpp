#pragma once
static const char* shortcutTitle(unsigned i) {
    static constexpr const char *names[]={"Start / Stop","Pause / Resume","Save replay"};
    return tr(names[i]);
}
static const char* shortcutError(u32 rc) {
    return tr(rc==4?"Shortcut already in use":
              rc==5?"System action unavailable":"Settings not saved");
}

// A separate GUI keeps A, B, touch and scrolling away from the list underneath.
class SwapShortcuts : public tsl::Gui {
    Frame* page;
    static constexpr int Left=24,Width=400,Center=Left+Width/2,Top=208;
    static constexpr int Inset=20,Inner=Width-2*Inset,Column=(Inner-36)/2;
    static constexpr int Row=86,Footer=Top+64+2*Row,Bottom=Footer+68;
    unsigned actions[2];
    layout::Line keys[2]{};
    std::function<void()> accept;
    int pressed=-1;
    static int buttonAt(int x,int y) {
        if(x<Left || x>=Left+Width || y<Footer || y>=Bottom) return -1;
        return x<Center?0:1;
    }
    void draw(Renderer* r) {
        page->drawBase(r);
        // A single tonal scale follows the user's theme, including light themes.
        const auto tone=[](float ink) {
            return Renderer::a(tsl::lerpColor(tsl::defaultTextColor,tsl::defaultBackgroundColor,ink));
        };
        const auto text=tone(1),secondary=tone(.68f),rule=tone(.26f);
        const int radius=ult::useSwitch2Style?14:9;
        r->drawRect(0,0,448,720,Renderer::a(tsl::Color(0,0,0,10)));
        r->drawRoundedRect(Left,Top,Width,Bottom-Top,radius,tone(.10f));
        r->drawBorderedRoundedRect(Left,Top,Width,Bottom-Top,1,radius,rule);

        const auto label=[&](const layout::Line& line,int x,int cy,tsl::Color color) {
            paintLine(r,line,x,r->getVerticalCenterBaseline(cy-15,30,line.font),color);
        };
        constexpr int start=Left+Inset,end=start+Inner;
        label(layout::fit(r,tr("Swap shortcuts?"),Inner,24),start,Top+32,text);
        r->drawRect(start,Top+64,Inner,1,rule);

        // The same two labels trade places. Keep one size and the same edges
        // for both rows, even if one localized shortcut is substantially longer.
        if(!keys[0].font) {
            int font=19;
            for(const auto& key:keys) font=std::min(font,layout::fit(r,key.text,Column,font).font);
            for(auto& key:keys) key=layout::fit(r,key.text,Column,font);
        }
        const auto arrow=layout::fit(r,"→",28,20);
        for(int i=0;i<2;++i) {
            const int y=Top+64+Row*i;
            label(layout::fit(r,shortcutTitle(actions[i]),Inner,16),start,y+26,secondary);
            label(keys[i],start,y+56,secondary);
            label(arrow,Center-arrow.width/2,y+56,secondary);
            label(keys[1-i],end-keys[1-i].width,y+56,text);
        }

        r->drawRect(Left+1,Footer,Width-2,1,rule);
        r->drawRect(Center,Footer+20,1,Bottom-Footer-40,rule);
        for(int i=0;i<2;++i) {
            const int cx=Left+Width/4+i*Width/2;
            if(pressed==i) r->drawRoundedRect(cx-Width/4+8,Footer+8,Width/2-16,Bottom-Footer-16,8,tone(.2f));
            const auto button=layout::fit(r,(i?"":"")+ult::GAP_2+tr(i?"Swap":"Cancel"),Width/2-32,20);
            label(button,cx-button.width/2,(Footer+Bottom)/2,i?text:tone(.84f));
        }
        drawPageAnimation(r);
        submitMenu(r);
    }
    struct Panel : tsl::elm::Element {
        SwapShortcuts& dialog;
        explicit Panel(SwapShortcuts& owner):dialog(owner) {}
        void layout(u16,u16,u16,u16) override {}
        Element* requestFocus(Element*,tsl::FocusDirection) override { return this; }
        void drawHighlight(Renderer*) override {}
        void drawFocusBackground(Renderer*) override {}
        void draw(Renderer* r) override { dialog.draw(r); }
        bool onTouch(tsl::elm::TouchEvent e,s32 x,s32 y,s32,s32,s32 ix,s32 iy) override {
            using Touch=tsl::elm::TouchEvent;
            const int hit=buttonAt(x,y);
            if(e==Touch::Touch) dialog.pressed=hit;
            if(e==Touch::Scroll || hit!=buttonAt(ix,iy)) dialog.pressed=-1;
            if(e==Touch::Release) {
                if(dialog.pressed==0) ult::simulatedBack.store(true);
                if(dialog.pressed==1) ult::simulatedSelect.store(true);
                dialog.pressed=-1;
            }
            return true;
        }
    };
public:
    SwapShortcuts(Frame* frame,hot::Set current,unsigned a,unsigned b,std::function<void()> save)
        :page(frame),actions{a,b},accept(std::move(save)) {
        for(int i=0;i<2;++i) keys[i].text=keyLabel(current.action[actions[i]]);
    }
    tsl::elm::Element* createUI() override { return new Panel(*this); }
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const bool cancel=ult::simulatedBack.exchange(false) || (down&HidNpadButton_B);
        const bool swap=ult::simulatedSelect.exchange(false) || (down&HidNpadButton_A);
        if(swap && !cancel) accept();
        if(swap || cancel) tsl::goBack();
        return true;
    }
};

class KeyChoice : public AutoRow<Item> {
    u64 shakeStart=0;
    // Occupied gestures show their owner instead of the empty Switch 2 radio.
    s32 valueReservedWidth(Renderer* r) override {
        return m_flags.m_radioSelector?Item::valueReservedWidth(r):layout::width(r,m_value,17)+66;
    }
    void drawValue(Renderer *r,s32 offset,bool clicked) override {
        if(m_flags.m_radioSelector) return Item::drawValue(r,offset,clicked);
        const auto y=r->getVerticalCenterBaseline(getY(),m_listItemHeight,17);
        r->drawString(m_value,false,getX()+m_maxWidth+47,y,17,
                      m_flags.m_hasCustomValueColor?m_customValueColor:tsl::unfocusedColor);
    }
public:
    using AutoRow::AutoRow;
    bool hidden=false;
    void alert(bool active) {
        if(active) {
            setTextColor(errorInk());
            setValueColor(errorInk());
            shakeStart=uiTime();
        } else {
            clearTextColor();
            clearValueColor();
            shakeStart=0;
        }
    }
    void layout(u16 x,u16 y,u16 w,u16 h) override {
        if(hidden) setBoundaries(getX(),getY(),0,0);
        else Item::layout(x,y,w,h);
    }
    void drawSeparators(Renderer* r) override {
        if(!hidden) Item::drawSeparators(r);
    }
    void draw(Renderer* r) override {
        if(hidden) return;
        if(!shakeStart) return AutoRow::draw(r);
        // The trigger or duration can have focus while this row needs to shake.
        const auto elapsed=uiTime()-shakeStart;
        if(elapsed>=360) shakeStart=0;
        const int x=getX();
        setBoundaries(x+shake(elapsed),getY(),getWidth(),getHeight());
        AutoRow::draw(r);
        setBoundaries(x,getY(),getWidth(),getHeight());
    }
    Element* requestFocus(Element* old,tsl::FocusDirection dir) override {
        return hidden || isLocked?nullptr:AutoRow::requestFocus(old,dir);
    }
};
class KeyHeading : public Heading {
public:
    using Heading::Heading;
    bool muted=false;
    void draw(Renderer* r) override {
        if(!muted) return Heading::draw(r);
        const int y=getBottomBound()-16;
        r->drawRect(getX()+7,y-17,4,22,Renderer::a(tsl::trackBarEmptyColor));
        paintLine(r,layout::fit(r,getText(),getWidth()-24,16),getX()+21,y,tsl::unfocusedColor);
    }
};

class EditShortcut : public tsl::Gui {
    using Duration=DependentBar<tsl::elm::NamedStepTrackBarV2,false>;
    u32& config;
    hot::Set& set;
    u8& status;
    unsigned index;
    Frame* frame;
    Item* trigger;
    Duration* duration;
    Heading* title;
    KeyHeading *captureTitle,*combos;
    List* list;
    KeyChoice* keys[omnirec::KeyCount]{};
    KeyChoice* triple;
    // A conflicting edit belongs to this page only. Back discards it without IPC.
    hot::Binding draft{0};
    u64 expires=0;
    KeyChoice* errorRow=nullptr;
    void clearWarning() {
        if(errorRow) {
            errorRow->alert(false);
            errorRow=nullptr;
        }
        title->setText(tr("Shortcut activation"));
        expires=0;
    }
    hot::Binding current() const {return draft.key?draft:set.action[index];}
    static hot::Binding choice(hot::Binding b,unsigned key,unsigned taps) {
        b.key=key;
        if(b.click()) b.taps=taps;
        return b;
    }
    void warn(const char* text) {
        clearWarning();
        title->error(text);
        if(draft.key) {
            errorRow=draft.click() && draft.taps==3?triple:keys[draft.key];
        } else {
            expires=uiTime()+2600;
            auto* focus=getFocusedElement();
            if(focus==triple) errorRow=triple;
            else for(auto* row:keys) if(row && focus==row) errorRow=row;
            if(focus && !errorRow) focus->shakeHighlight(tsl::FocusDirection::Right,true);
        }
        if(errorRow) errorRow->alert(true);
    }
    void preview(hot::Binding b) {
        const auto ink=draft.key?errorInk():b.enabled()?tsl::onTextColor:tsl::unfocusedColor;
        frame->detail={b.enabled()?keyLabel(b):tr("No shortcut"),ink,18};
    }
    void refresh() {
        const auto b=current();
        const bool locked=!b.enabled();
        const bool press=b.trigger==hot::Tap;
        clearWarning();
        preview(b);
        trigger->setValue(tr(locked?"Disabled":press?"Press":"Hold"));
        duration->disabled=b.trigger!=hot::Long;
        duration->setValueAndIndex(b.step-1);
        captureTitle->muted=combos->muted=locked;
        // Keep the same list nodes across mode changes, including rapid A presses.
        const bool hideTriple=!press;
        if(triple->hidden!=hideTriple) {
            triple->hidden=hideTriple;
            if(!press && getFocusedElement()==triple)
                requestFocus(keys[omnirec::Capture],tsl::FocusDirection::None,false);
            list->invalidate();
        }
        auto updateRow=[&](KeyChoice* item,unsigned key,unsigned taps) {
            const auto slot=choice(b,key,taps);
            if(key==omnirec::Capture)
                item->setText(press?keyLabel(slot):glyph(key));
            lockFeedback(item,locked);
            const auto owner=set.conflict(index,slot);
            const bool occupied=owner!=hot::Count && set.action[owner].key==key;
            item->setRadioSelector(!occupied);
            const bool selected=b.key==key && (!b.click() || b.taps==taps);
            item->setValue(occupied?shortcutTitle(owner):selected?ult::CHECKMARK_SYMBOL:"");
        };
        for(unsigned key:hot::order) if(keys[key]) updateRow(keys[key],key,2);
        if(press) updateRow(triple,omnirec::Capture,3);
        if(draft.key) warn(tr("Shortcut in use · Not saved"));
    }
    void save(hot::Set next) {
        if(next.pack()!=set.pack()) {
            u32 rc=0;
            if(!sendSettings(hot::request(next),rc) || rc) {
                refresh();
                if(!warnIfRecording(rc)) warn(shortcutError(rc));
                return;
            }
            set=next;
            config=omnirec::showRecord(config,set.action[hot::Record]);
            if(!set.usesCapture()) status=0;
        }
        draft.key=0;
        refresh();
    }
    void change(hot::Binding candidate) {
        if(candidate.enabled() && ((reserved()&(1u<<candidate.key)) ||
                                   set.conflict(index,candidate)!=hot::Count)) {
            draft=candidate;
            refresh();
            return;
        }
        auto next=set;
        next.action[index]=candidate;
        save(next);
    }
    void adjustHold(unsigned step,bool final) {
        auto b=current();
        if(b.trigger!=hot::Long) return;
        const bool changed=b.step!=step;
        b.step=step;
        if(final && changed) change(b);
        else preview(b);
    }
    void cycle() {
        auto b=current();
        b.trigger=(b.trigger+1)%3;
        change(b);
    }
    void choose(unsigned key,unsigned taps=2) {
        const auto b=current();
        if(!b.enabled() || (taps==3 && b.trigger!=hot::Tap)) return;
        if(reserved()&(1u<<key)) return warn(tr("Shortcut already in use"));
        const auto candidate=choice(b,key,taps);
        const auto owner=set.conflict(index,candidate);
        if(draft.key || owner==hot::Count) return change(candidate);
        // Swap only exact, saved gestures on deliberate selection.
        if(set.action[owner].key!=key) return warn(tr("Shortcut already in use"));
        tsl::changeTo<SwapShortcuts>(frame,set,index,owner,[this,owner] {
            save(set.exchanged(index,owner));
        });
    }
public:
    EditShortcut(u32& raw,hot::Set& bindings,u8& state,unsigned action)
        :config(raw),set(bindings),status(state),index(action) {}
    void update() override {
        if(expires && uiTime()>=expires) clearWarning();
    }
    tsl::elm::Element* createUI() override {
        frame=new Frame(shortcutTitle(index));
        list=new List();
        title=new Heading(tr("Shortcut activation"));
        list->addItem(title);
        trigger=new AutoRow<tsl::elm::MiniListItem>(tr("Trigger mode"));
        trigger->setClickListener([this](u64 down) {
            if(!(down&HidNpadButton_A)) return false;
            cycle();
            return true;
        });
        list->addItem(trigger);
        std::vector<std::string> steps;
        for(unsigned i=1;i<=6;++i) steps.push_back(shortcutHoldLabel(i));
        duration=new Duration(tr("Hold time"),"",steps,nullptr,nullptr,{},"",true,true);
        duration->setSimpleCallback([this](s16 step,s16) {
            adjustHold(step+1,duration->isFinalUpdate());
        });
        list->addItem(duration);
        captureTitle=new KeyHeading(tr("Capture button"));
        combos=new KeyHeading(tr("Button combinations"));
        list->addItem(captureTitle);
        auto addChoice=[&](unsigned key,unsigned taps) {
            auto* item=new KeyChoice(glyph(key));
            item->setClickListener([this,key,taps](u64 down) {
                if(!(down&HidNpadButton_A)) return false;
                choose(key,taps);
                return true;
            });
            list->addItem(item);
            return item;
        };
        keys[omnirec::Capture]=addChoice(omnirec::Capture,2);
        triple=addChoice(omnirec::Capture,3);
        list->addItem(combos);
        const auto blocked=reserved();
        for(unsigned key:hot::order)
            if(key!=omnirec::Capture && !(blocked&(1u<<key))) keys[key]=addChoice(key,2);
        refresh();
        frame->setContent(list);
        return frame;
    }
};

class Shortcuts : public tsl::Gui {
    u32& config;
    hot::Set& set;
    u8 &status,&gap;
    Item* rows[hot::Count]{};
    List* list;
    Heading *title,*capture=nullptr;
    LocalBar<tsl::elm::NamedStepTrackBarV2>* interval=nullptr;
    tsl::elm::CustomDrawer* note=nullptr;
    u64 last=0;
    static std::string captureHeading() {
        return glyph(omnirec::Capture)+" "+tr("Capture button");
    }
    void syncInterval() {
        if(!set.tapMask()) {
            if(capture) {
                list->removeItem(note);
                list->removeItem(interval);
                list->removeItem(capture);
                capture=nullptr;
                interval=nullptr;
                note=nullptr;
            }
            return;
        }
        if(capture) return;
        capture=new Heading(captureHeading());
        list->addItem(capture);
        std::vector<std::string> steps;
        for(unsigned i=0;i<=omnirec::GapMaxStep;++i) steps.push_back(std::to_string(omnirec::gapMs(i))+" ms");
        interval=new LocalBar<tsl::elm::NamedStepTrackBarV2>(tr("Tap interval"),"",steps,nullptr,nullptr,{},"",true,true);
        interval->setValueAndIndex(gap);
        interval->setSimpleCallback([this](s16 step,s16) {
            if(!interval || !interval->isFinalUpdate() || step==gap) return;
            u32 rc=0;
            if(!sendSettings(omnirec::tapGapRequest(config,step),rc) || rc) {
                interval->setValueAndIndex(gap);
                if(!warnIfRecording(rc)) capture->error(shortcutError(rc));
            } else {
                gap=step;
                capture->setText(captureHeading());
            }
        });
        list->addItem(interval);
        constexpr int noteFont=15,noteBaseline=layout::afterFocus+noteFont;
        note=new tsl::elm::CustomDrawer([since=uiTime()](Renderer *r,s32 x,s32 y,s32 w,s32){
            auto line=layout::fit(r,tr("Longer intervals delay screenshots"),int(w)-32,noteFont,noteFont);
            paintLine(r,line,x+16,y+noteBaseline,Renderer::a(tsl::style::color::ColorDescription),since);
        });
        list->addItem(note,noteBaseline+12);
    }
public:
    Shortcuts(u32& raw,hot::Set& bindings,u8& state,u8& step):config(raw),set(bindings),status(state),gap(step) {}
    void update() override {
        if(last==set.pack()) return;
        last=set.pack();
        const auto available=set.available(reserved());
        title->setText(tr("Assignments"));
        for(unsigned i=0;i<hot::Count;++i) {
            const auto b=available.action[i];
            rows[i]->setValue(keyLabel(b));
            if(b.enabled()) rows[i]->clearValueColor();
            else rows[i]->setValueColor(tsl::unfocusedColor);
        }
        if(available.pack()!=last) title->error(tr("Shortcut already in use"));
        else if((status&4) && set.usesCapture()) title->error(tr("System action unavailable"));
        syncInterval();
    }
    tsl::elm::Element* createUI() override {
        auto frame=new Frame(tr("Shortcuts"));
        list=new List();
        title=new Heading(tr("Assignments"));
        list->addItem(title);
        for(unsigned i=0;i<hot::Count;++i) {
            auto row=new SubmenuRow(shortcutTitle(i));
            rows[i]=row;
            row->setClickListener([this,i](u64 down) {
                if(!(down&HidNpadButton_A)) return false;
                tsl::changeTo<EditShortcut>(config,set,status,i);
                return true;
            });
            list->addItem(row);
        }
        update();
        frame->setContent(list);
        return frame;
    }
};
