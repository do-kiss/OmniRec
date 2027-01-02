#pragma once
static u64 uiTime() { return armTicksToNs(armGetSystemTick())/1000000; }
static tsl::Color errorInk() { return tsl::Color(15,3,4,15); }
static int shake(u64 elapsed) {
    return elapsed<360?int(7.f*(1-elapsed/360.f)*std::sin(elapsed*.07f)):0;
}
static void paintLine(Renderer* r,const layout::Line& f,int x,int y,tsl::Color color,
                      u64 since=0,int top=97,int bottom=647,bool scroll=true,
                      const std::vector<std::string>* dimmed=nullptr) {
    if(f.width<=0) return;
    if(f.overflow) {
        top=std::max(top,y-f.font-6);
        bottom=std::min(bottom,y+10);
        if(bottom<=top) return;
        r->enableScissoring(x,top,f.width,bottom-top);
        if(scroll) x-=layout::offset(f.overflow,uiTime()-since);
    }
    if(dimmed) r->drawStringWithColoredSections(f.text,false,*dimmed,x,y,f.font,color,tsl::unfocusedColor);
    else r->drawString(f.text,false,x,y,f.font,color);
    if(f.overflow) r->disableScissoring();
}

class Heading : public tsl::elm::CategoryHeader {
    std::string warning;
    u64 since=0,titleSince=0;
public:
    using CategoryHeader::CategoryHeader;
    void setText(const std::string& title) {
        warning.clear();
        if(getText()!=title) titleSince=0;
        CategoryHeader::setText(title);
    }
    void error(const char* msg) { warning=msg; since=uiTime(); }
    void draw(Renderer* r) override {
        const int y=getBottomBound()-16;
        if(warning.empty()) {
            const int room=int(getWidth())-24;
            const auto line=layout::fit(r,getText(),room,16,16);
            if(!line.overflow) return CategoryHeader::draw(r);
            if(!titleSince) titleSince=uiTime();
            // Ultrahand headings use a peak of 100 px/s. Increase it to 150.
            const auto travel=(20ULL*line.overflow+2)/3;
            const auto phase=(uiTime()-titleSince)%(1700+travel);
            const int dx=phase<850?0:std::min(line.overflow,int((phase-850)*3/20));
            r->drawRect(getX()+7,y-17,4,22,Renderer::a(tsl::headerSeparatorColor));
            r->enableScissoring(getX()+21,97,room,550);
            r->drawStringWithColoredSections(line.text,false,tsl::s_dividerSpecialChars,
                getX()+21-dx,y,16,tsl::headerTextColor,tsl::textSeparatorColor);
            r->disableScissoring();
            return;
        }
        const auto red=Renderer::a(errorInk());
        r->drawRect(getX()+7,y-17,4,22,red);
        paintLine(r,layout::fit(r,warning,getWidth()-35,16,16),
                  getX()+21+shake(uiTime()-since),y,red,since);
    }
};

// Ultrahand normally scrolls only the focused label. Preserve its original
// value, radio controls and interaction, and give long titles a local viewport.
template<class Base,bool FocusOnly=false,int MinFont=18>
class AutoRow : public Base {
    u64 since=0;
    std::string last;
public:
    using Base::Base;
    void draw(Renderer* r) override { drawInset(r,0); }
protected:
    void drawInset(Renderer* r,int inset) {
        const int room=int(this->getWidth())-this->valueReservedWidth(r)+16-inset;
        auto& title=this->m_text_clean;
        if(room<=0 || (!inset && layout::width(r,title,23)<=room)) {
            since=0;
            return Base::draw(r);
        }
        const bool scroll=!FocusOnly || this->m_focused;
        if(!scroll) since=0;
        else if(!since || last!=title) { last=title; since=uiTime(); }
        std::string saved;
        saved.swap(title);
        this->m_maxWidth=0;
        Base::draw(r);
        saved.swap(title);
        this->m_maxWidth=0;
        const auto ink=this->m_flags.m_hasCustomTextColor?this->m_customTextColor:
            this->m_focused && ult::useSelectionText?tsl::selectedTextColor:tsl::defaultTextColor;
        const auto line=layout::fit(r,title,room,23,FocusOnly?23:MinFont);
        paintLine(r,line,this->getX()+19+inset,
            r->getVerticalCenterBaseline(this->getY(),this->m_listItemHeight,line.font),ink,since,97,647,scroll);
    }
};
// Keep Ultrahand's slider geometry, selection and value rendering.
template<class Base>
class LocalBar : public Base {
public:
    using Base::Base;
    void draw(Renderer* r) override {
        std::string label;
        label.swap(this->m_labelShown);
        Base::draw(r);
        label.swap(this->m_labelShown);
        const int x=this->barX();
        const int room=int(this->getWidth())-17-x-12-layout::width(r,this->m_valuePart,16);
        const auto line=layout::fit(r,this->m_labelShown,room,16);
        paintLine(r,line,x,this->getY()+30,
            (!this->m_focused || !ult::useSelectionText)?tsl::defaultTextColor:tsl::selectedTextColor);
    }
};

// Leave enough of the title visible for the native scrolling list label.
class SettingItem : public Item {
protected:
    layout::Line value{};
public:
    using Item::Item;
    s32 valueReservedWidth(Renderer* r) override {
        value=layout::fit(r,m_value,int(getWidth())-172,20);
        return m_value.empty()?62:value.width+66;
    }
    void drawValue(Renderer* r,s32 offset,bool clicked) override {
        if(value.font==20 || value.text.empty()) return Item::drawValue(r,offset,clicked);
        const auto y=r->getVerticalCenterBaseline(getY(),m_listItemHeight,value.font);
        paintLine(r,value,getX()+getWidth()-19-value.width,y,
            isLocked?tsl::unfocusedColor:clicked?tsl::clickTextColor:tsl::onTextColor);
    }
};

// Navigation rows share a fixed, theme-coloured arrow column. The two
// labels can shrink independently without moving or scaling that arrow.
class SubmenuRow : public AutoRow<SettingItem,false,12> {
    int measured=0,arrow=0;
    static constexpr int gap=8;
    s32 valueReservedWidth(Renderer*) override { return value.width+arrow+66; }
    void drawValue(Renderer* r,s32,bool clicked) override {
        const int right=getX()+getWidth()-19;
        const auto icon=isLocked?tsl::unfocusedColor:clicked?tsl::clickTextColor:
            m_focused && ult::useSelectionText?tsl::selectedTextColor:tsl::defaultTextColor;
        if(arrow) r->drawString(ult::DROPDOWN_SYMBOL,false,right-arrow+gap,
            r->getVerticalCenterBaseline(getY(),m_listItemHeight,20),20,icon);
        // A read-only status, such as the live timer, keeps its accent.
        const bool custom=m_flags.m_hasCustomValueColor && (!isLocked || !arrow);
        const auto ink=custom?m_customValueColor:isLocked?tsl::unfocusedColor:
            m_focused && ult::useSelectionValue?(clicked?tsl::clickTextColor:tsl::selectedValueTextColor):
            faintValue()?tsl::offTextColor:tsl::onTextColor;
        paintLine(r,value,right-arrow-value.width,
            r->getVerticalCenterBaseline(getY(),m_listItemHeight,value.font),ink,0,97,647,true,
            isLocked?nullptr:mutedParts());
    }
protected:
    virtual const std::vector<std::string>* mutedParts() const { return nullptr; }
    void setSubmenuTitle(const char *title) { setText(title); measured=0; }
    void drawSubmenu(Renderer* r,int inset,bool showArrow=true) {
        // Measure both labels before AutoRow temporarily hides the title.
        if(measured!=int(getWidth())-inset || value.text!=m_value || bool(arrow)!=showArrow) {
            measured=int(getWidth())-inset;
            arrow=showArrow?layout::width(r,ult::DROPDOWN_SYMBOL,20)+gap:0;
            value=layout::row(r,m_text_clean,m_value,measured-38-arrow,23,20).right;
            m_maxWidth=0;
        }
        AutoRow::drawInset(r,inset);
    }
public:
    using AutoRow::AutoRow;
    void draw(Renderer* r) override { drawSubmenu(r,0); }
};
