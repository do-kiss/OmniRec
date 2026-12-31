#pragma once
static const char* shortcutTitle(unsigned i) {
    static constexpr const char *names[]={"Start / Stop","Pause / Resume","Save replay"};
    return tr(names[i]);
}
static const char* shortcutError(u32 rc) {
    return tr(rc==1?"Stop recording first":rc==4?"Shortcut already in use":
              rc==5?"System action unavailable":"Settings not saved");
}

// A separate GUI keeps A, B, touch and scrolling away from the list underneath.
class SwapShortcuts : public tsl::Gui {
    Frame* page;
    hot::Set before;
    unsigned first,second;
    std::function<void()> accept;
    void draw(Renderer* r) {
        page->drawBase(r);
        const auto white=Renderer::a(tsl::Color(15,15,15,15));
        const auto muted=Renderer::a(tsl::Color(10,11,12,15));
        const auto accent=Renderer::a(tsl::Color(4,14,13,15));
        r->drawRect(0,0,448,720,Renderer::a(tsl::Color(0,0,0,9)));
        r->drawRoundedRect(26,204,396,312,22,Renderer::a(tsl::Color(2,2,3,15)));
        auto center=[&](const std::string& text,int x,int y,int w,int font,tsl::Color color) {
            const auto line=layout::fit(r,text,w,font);
            paintLine(r,line,x-line.width/2,y,color);
        };
        center(tr("Swap shortcuts?"),224,248,346,24,white);
        int y=287;
        for(unsigned i:{first,second}) {
            const unsigned other=i==first?second:first;
            center(shortcutTitle(i),224,y,346,18,white);
            center(keyLabel(before.action[i]),127,y+31,156,17,muted);
            center("→",224,y+31,30,20,muted);
            center(keyLabel(before.action[other]),321,y+31,156,17,accent);
            y+=79;
        }
        r->drawRect(48,433,352,1,Renderer::a(tsl::Color(5,5,6,15)));
        center(std::string(" ")+tr("Cancel"),135,483,164,20,white);
        center(std::string(" ")+tr("Swap"),313,483,164,20,accent);
        drawPageSave(r);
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
            if(e==tsl::elm::TouchEvent::Release && y>=434 && y<=516 && iy>=434 && iy<=516 &&
               x>=26 && x<=422 && (x>=224)==(ix>=224)) {
                if(x<224) ult::simulatedBack.store(true);
                else ult::simulatedSelect.store(true);
            }
            return true;
        }
    };
public:
    SwapShortcuts(Frame* frame,hot::Set current,unsigned a,unsigned b,std::function<void()> save)
        :page(frame),before(current),first(a),second(b),accept(std::move(save)) {}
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
    // Occupied chords show an owner instead of the empty Switch 2 radio.
    s32 valueReservedWidth(Renderer* r) override {
        return m_flags.m_radioSelector?Item::valueReservedWidth(r):layout::width(r,m_value,17)+66;
    }
    void drawValue(Renderer *r,s32 offset,bool clicked) override {
        if(m_flags.m_radioSelector) return Item::drawValue(r,offset,clicked);
        const auto y=r->getVerticalCenterBaseline(getY(),m_listItemHeight,17);
        r->drawString(m_value,false,getX()+m_maxWidth+47,y,17,tsl::unfocusedColor);
    }
public:
    using AutoRow::AutoRow;
    Element* requestFocus(Element* old,tsl::FocusDirection dir) override {
        return isLocked?nullptr:AutoRow::requestFocus(old,dir);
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
    KeyHeading *system,*combos;
    KeyChoice* keys[omnirec::KeyCount]{};
    u64 expires=0;
    KeyChoice* errorRow=nullptr;
    void clearWarning() {
        if(errorRow) {
            errorRow->clearTextColor();
            errorRow=nullptr;
        }
        title->setText(tr("Shortcut activation"));
        expires=0;
    }
    hot::Binding current() const {return set.action[index];}
    unsigned comboOwner(unsigned key) const {
        // Capture has three independent gestures. Only an exact chord can
        // be exchanged, not a different chord sharing some of its buttons.
        if(key!=omnirec::Capture) for(unsigned i=0;i<hot::Count;++i) {
            const auto b=set.action[i];
            if(i!=index && b.enabled() && b.key==key) return i;
        }
        return hot::Count;
    }
    void warn(const char* text) {
        clearWarning();
        title->error(text);
        expires=uiTime()+2600;
        if(auto* focus=getFocusedElement()) {
            focus->shakeHighlight(tsl::FocusDirection::Right,true);
            // The heading may be above the viewport in the long combo list.
            for(auto* row:keys) if(focus==row) {
                errorRow=row;
                row->setTextColor(errorInk());
            }
        }
    }
    void refresh() {
        const auto b=current();
        const bool locked=!b.enabled();
        clearWarning();
        title->setValue(locked?"":keyLabel(b),tsl::onTextColor);
        trigger->setValue(tr(locked?"Off":b.trigger==hot::Tap?"Tap":"Hold"));
        duration->disabled=b.trigger!=hot::Long;
        duration->setValueAndIndex(b.step-1);
        system->muted=combos->muted=locked;
        for(unsigned key:hot::order) {
            auto* item=keys[key];
            if(!item) continue;
            lockFeedback(item,locked);
            const auto owner=comboOwner(key);
            if(key!=omnirec::Capture) item->setRadioSelector(owner==hot::Count);
            std::string value;
            if(owner!=hot::Count) value=shortcutTitle(owner);
            else if(key==b.key) {
                if(b.click()) value=std::string(tr(b.taps==2?"Double tap":"Triple tap"))+" ";
                value+=ult::CHECKMARK_SYMBOL;
            }
            item->setValue(value);
        }
    }
    bool save(hot::Set next) {
        if(next.pack()==set.pack()) return true;
        u32 rc=0;
        if(!sendSettings(hot::request(next),rc) || rc) {
            refresh();
            warn(shortcutError(rc));
            return false;
        }
        set=next;
        config=omnirec::showRecord(config,set.action[hot::Record]);
        if(!set.usesCapture()) status=0;
        refresh();
        return true;
    }
    bool change(hot::Binding candidate) {
        auto next=set;
        next.action[index]=candidate;
        return save(next);
    }
    void cycle() {
        auto b=current();
        b.trigger=(b.trigger+1)%3;
        const auto original=b.bits();
        if(!set.resolve(index,b,reserved())) return warn(tr("Shortcut already in use"));
        if(change(b) && original!=b.bits()) warn(tr("Shortcut reassigned"));
    }
    void choose(unsigned key) {
        auto b=current();
        if(!b.enabled()) return;
        if(reserved()&(1u<<key)) return warn(tr("Shortcut already in use"));
        const bool repeat=b.key==key;
        b.key=key;
        if(b.click()) {
            if(repeat) b.taps=5-b.taps;
            else if(set.conflict(index,b)!=hot::Count) {
                auto alternate=b;
                alternate.taps=5-b.taps;
                if(set.conflict(index,alternate)==hot::Count) b=alternate;
            }
        }
        const auto owner=set.conflict(index,b);
        if(owner==hot::Count) { change(b); return; }
        // A partially overlapping chord cannot be exchanged for a different chord.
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
        auto list=new List();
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
            auto b=current();
            if(b.trigger!=hot::Long || !duration->isFinalUpdate() || b.step==step+1) return;
            b.step=step+1;
            change(b);
        });
        list->addItem(duration);
        system=new KeyHeading(tr("System button"));
        combos=new KeyHeading(tr("Button combinations"));
        list->addItem(system);
        const auto blocked=reserved();
        for(unsigned key:hot::order) {
            if(key==hot::order[1]) list->addItem(combos);
            if(blocked&(1u<<key)) continue;
            auto item=new KeyChoice(glyph(key));
            keys[key]=item;
            if(key==omnirec::Capture) item->setRadioLabelSelector();
            item->setClickListener([this,key](u64 down) {
                if(!(down&HidNpadButton_A)) return false;
                choose(key);
                return true;
            });
            list->addItem(item);
        }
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
        capture=new Heading(tr("Capture button"));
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
                capture->error(shortcutError(rc));
            } else {
                gap=step;
                capture->setText(tr("Capture button"));
            }
        });
        list->addItem(interval);
        note=new tsl::elm::CustomDrawer([since=uiTime()](Renderer *r,s32 x,s32 y,s32 w,s32){
            auto line=layout::fit(r,tr("Longer intervals delay screenshots"),int(w)-32,15,15);
            paintLine(r,line,x+16,y+18,Renderer::a(tsl::style::color::ColorDescription),since);
        });
        list->addItem(note,30);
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
