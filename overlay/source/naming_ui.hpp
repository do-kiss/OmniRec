static constexpr const char *nameBases[]={"Start time","End time","Video length","Start and end"};
static constexpr const char *nameStyles[]={"Standard","Compact","Full"};
static std::string nameExample(unsigned rule,bool mp4) {
    omnirec::names::Stem stem{};
    auto basis=omnirec::names::basis(rule);
    omnirec::names::stem(stem,rule,basis==0?"20261218153025":basis==1?"20261218153444":basis==2?"000419":"2026121815302520261218153444");
    omnirec::names::Filename name{};
    omnirec::names::filename(name,stem,0,mp4);
    return name;
}
class NamingMenu : public tsl::Gui {
    u32& config;
    bool mp4;
    Item* bases[omnirec::names::Bases]{};
    Item* styles[omnirec::names::Styles]{};
    tsl::elm::ToggleListItem *prefix=nullptr;
    std::string example;
    u64 epoch=0;
    void preview(Renderer *r,int x,int y,int w) {
        const int top=std::max(y,97),bottom=std::min(647,y+40);
        if(top>=bottom) return;
        const int width=w-24;
        const int textWidth=r->getTextDimensions(example,false,18).first;
        const int period=textWidth+48;
        if(!epoch) epoch=uiTime();
        const auto age=uiTime()-epoch;
        const int offset=age<850?0:int(((age-850)/20)%period);
        r->enableScissoring(x+12,top,width,bottom-top);
        for(int left=-offset;left<width;left+=period)
            r->drawString(example,false,x+12+left,y+26,18,Renderer::a(tsl::defaultTextColor));
        r->disableScissoring();
    }
    Heading* hint=nullptr;
    void refresh() {
        const unsigned rule=omnirec::naming(config);
        for(unsigned i=0;i<omnirec::names::Bases;++i)
            bases[i]->setValue(omnirec::names::basis(rule)==i?ult::CHECKMARK_SYMBOL:"");
        for(unsigned i=0;i<omnirec::names::Styles;++i)
            styles[i]->setValue(omnirec::names::style(rule)==i?ult::CHECKMARK_SYMBOL:"");
        example=nameExample(rule,mp4);
        epoch=0;
        if(prefix->getState()!=omnirec::names::prefixed(rule)) prefix->setState(omnirec::names::prefixed(rule));
        hint->setText(tr("Filename preview"));
    }
    void selectOption(unsigned index,bool basis) {
        const unsigned old=omnirec::naming(config);
        unsigned rule=basis?index*omnirec::names::Styles+omnirec::names::style(old):omnirec::names::basis(old)*omnirec::names::Styles+index;
        save(rule|(old&omnirec::names::NoPrefix));
    }
    void save(unsigned rule) {
        if(rule==omnirec::naming(config)) return;
        const u32 raw=omnirec::withNaming(config,rule);
        u32 rc=0;
        if(!sendSettings(raw,rc) || rc) {
            refresh();
            hint->error(rc==1?tr("Stop recording first"):tr("Could not save. Try again"));
            return;
        }
        config=raw; refresh();
    }
public:
    explicit NamingMenu(u32& cfg,bool useMp4):config(cfg),mp4(useMp4) {}
    tsl::elm::Element* createUI() override {
        auto frame=new Frame(tr("File naming"),"");
        auto list=new List();
        hint=new Heading(tr("Filename preview"));
        list->addItem(hint);
        list->addItem(new tsl::elm::CustomDrawer([this](Renderer *r,s32 x,s32 y,s32 w,s32){
            preview(r,x,y,w);
        }),40);
        for(bool basis:{true,false}) {
            list->addItem(new Heading(basis?tr("Name based on"):tr("Filename format")));
            for(unsigned i=0;i<(basis?omnirec::names::Bases:omnirec::names::Styles);++i) {
                auto item=new AutoRow<tsl::elm::MiniListItem>(tr(basis?nameBases[i]:nameStyles[i]));
                item->setRadioSelector();
                item->setClickListener([this,i,basis](u64 down) {
                    if(!(down&HidNpadButton_A)) return false;
                    selectOption(i,basis); return true;
                });
                if(basis) bases[i]=item; else styles[i]=item;
                list->addItem(item);
            }
        }
        prefix=new AutoRow<tsl::elm::ToggleListItem>(tr("OmniRec prefix"),omnirec::names::prefixed(omnirec::naming(config)),tr("On"),tr("Off"),true);
        prefix->setStateChangedListener([this](bool on){
            save(omnirec::names::pattern(omnirec::naming(config))|(on?0u:omnirec::names::NoPrefix));
        });
        list->addItem(prefix);
        refresh();
        frame->setContent(list);
        return frame;
    }
};
