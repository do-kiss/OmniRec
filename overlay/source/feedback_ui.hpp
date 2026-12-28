#pragma once
namespace fb=omnirec::feedback;
static constexpr const char *sceneLabels[]={"Recording started","While recording","Save complete","Countdown cancelled","Recording failed","Countdown"};
static constexpr const char *motorLabels[]={"Off","Short pulse","Long pulse","Double pulse","Triple pulse"};
static constexpr const char *lightLabels[]={"Off","One flash","Two flashes","Three flashes","Breathing","Heartbeat","Rapid flash","Steady","Slow blink"};
static std::string effectLabel(fb::Effect e) {
    if(!e.motor) return tr(lightLabels[e.light]);
    std::string label=tr(motorLabels[e.motor]);
    if(e.light) label+=" · "+std::string(tr(lightLabels[e.light]));
    return label;
}
// Local preview also works with the recorder stopped. Ultrahand already owns
// both HID services. Never leave a preview running after hiding the overlay.
static fb::Timeline<fb::Controller> previewPlayer;
static bool remotePreview=false;
static void drawPreviewRing(Renderer *r) {
    unsigned data=0;
    if(remotePreview && (packet&15)==2) data=(packet>>11)&0xfffff;
    else if(previewPlayer.previewEnd) {
        const auto now=uiTime();
        if(now<previewPlayer.previewEnd) data=(previewPlayer.total<<16)|unsigned(previewPlayer.previewEnd-now);
    }
    const auto left=data&65535;
    if(left && left<=5000)
        menuCard::draw(r,tsl::cfg::FramebufferWidth/2,tsl::cfg::FramebufferHeight/2,
                       11+(left-1)/1000,data,0,0,0);
}
static void stopPreview() {
    previewPlayer.reset(uiTime());
    if(remotePreview && serviceIsActive(&server)) {
        u32 rc=0;
        const u64 request=fb::EndPreview;
        serviceDispatchInOut(&server,21,request,rc);
    }
    remotePreview=false;
    if((packet&15)==2) packetTick=packet=0;
}
// Only the heading after the compact trigger row needs a shorter top margin.
// Keep the full native gap above HOME light, next to the slider focus border.
class AfterMiniHeading : public Heading {
public:
    using Heading::Heading;
    void layout(u16,u16,u16,u16) override {
        setBoundaries(getX(),getY(),getWidth(),42);
    }
};
class FeedbackMenu : public tsl::Gui {
    unsigned scene,seconds;
    RecorderFrame *frame=nullptr;
    fb::Effect effect;
    Item *parent,*timing=nullptr;
    Heading *title=nullptr;
    List *list=nullptr;
    using Bar=DependentBar<tsl::elm::TrackBarV2>;
    using Steps=DependentBar<tsl::elm::NamedStepTrackBarV2>;
    Bar *strength=nullptr,*brightness=nullptr;
    Steps *motor=nullptr,*lamp=nullptr,*repeat=nullptr,*speed=nullptr;
    std::vector<unsigned> lights;
    const char *heading() const {
        if(scene==fb::Countdown) return tr("Countdown feedback");
        return tr(scene==fb::Running?"HOME light":"Rumble");
    }
    fb::Effect selection() const {
        auto e=effect;
        if(motor) e.motor=motor->getIndex();
        if(strength) e.strength=strength->getProgress();
        e.light=lights[lamp->getIndex()];
        e.brightness=brightness->getProgress();
        e.speed=speed->getIndex();
        if(repeat) e.repeats=repeat->getIndex()+1;
        return e;
    }
    void dependencies(fb::Effect e) {
        frame->previewEnabled=e.enabled() && (scene!=fb::Countdown || seconds);
        if(strength) strength->disabled=!e.motor;
        brightness->disabled=!e.light;
        speed->disabled=!e.light || e.light==fb::Solid;
        if(repeat) repeat->disabled=!e.light;
    }
    void sync() {
        if(timing) timing->setValue(tr(effect.cadence==fb::Once?"At start only":"Every second"));
        if(motor) motor->setValueAndIndex(effect.motor);
        if(strength) strength->setValueAndIndex(effect.strength);
        for(unsigned i=0;i<lights.size();i++)
            if(lights[i]==effect.light) lamp->setValueAndIndex(i);
        brightness->setValueAndIndex(effect.brightness);
        speed->setValueAndIndex(effect.speed);
        if(repeat) repeat->setValueAndIndex(effect.repeats-1);
        dependencies(effect);
    }
    template<class T> T *bindBar(T *bar) {
        bar->setSimpleCallback([this,bar](s16,s16) {
            if(bar->disabled) return;
            if(remotePreview || previewPlayer.pending()) stopPreview();
            const auto next=selection();
            dependencies(next);
            if(bar->isFinalUpdate() && !save(next)) sync();
        });
        list->addItem(bar);
        return bar;
    }
    Steps *choices(const char *label,std::vector<std::string> names) {
        return bindBar(new Steps(tr(label),"",names,nullptr,nullptr,{},"",true,true));
    }
    bool save(fb::Effect next) {
        if(next.pack()==effect.pack()) return true;
        stopPreview();
        u32 rc=0;
        bool ok=false;
        if(!serviceIsActive(&server) && coreAbsent()) {
            ok=omnirec::ini::setEffect<omnirec::ini::OverlayFile>(scene,next);
        } else if(connectServer()) {
            auto request=fb::request(scene,next);
            ok=R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc)) && !rc;
        }
        if(!ok) {
            title->error(rc==1?tr("Stop recording first"):tr("Settings not saved"));
            return false;
        }
        effect=next;
        parent->setValue(effectLabel(effect));
        title->setText(heading());
        sync();
        return true;
    }
    void tryPreview() {
        title->setText(heading());
        const auto e=selection();
        const auto now=uiTime();
        if(!serviceIsActive(&server) && coreAbsent()) {
            remotePreview=false;
            previewPlayer.device.unavailable=false;
            previewPlayer.begin(e,{},now,now+seconds*1000,true);
            return;
        }
        previewPlayer.reset(now);
        u32 rc=0;
        const u64 request=fb::request(scene,e,fb::Preview);
        if(connectServer() && R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc)) && !rc) {
            remotePreview=true;
            packetTick=0;
        } else title->error(rc==1?tr("Stop recording first"):tr("Feedback unavailable"));
    }
public:
    FeedbackMenu(unsigned i,fb::Effect e,Item *item,unsigned n):scene(i),seconds(n),effect(e),parent(item){}
    ~FeedbackMenu() override { stopPreview(); }
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const bool tapped=ult::simulatedNextPage.exchange(false);
        if(!(down&HidNpadButton_Y) && !tapped) return false;
        if(frame->previewEnabled) tryPreview();
        return true;
    }
    void update() override {
        if(!previewPlayer.pending() && !previewPlayer.device.unavailable) return;
        if((packet&15)>=11) { stopPreview(); return; }
        previewPlayer.advance(uiTime(),0);
        if(previewPlayer.device.unavailable) {
            previewPlayer.device.unavailable=false;
            title->error(tr("Feedback unavailable"));
        }
    }
    tsl::elm::Element *createUI() override {
        frame=new RecorderFrame(this);
        frame->previewControls=true;
        setPageHeader(frame,tr(sceneLabels[scene]));
        list=new List();
        title=new Heading(heading());
        list->addItem(title);
        if(scene==fb::Countdown) {
            timing=new AutoRow<tsl::elm::MiniListItem>(tr("Trigger mode"));
            timing->setClickListener([this](u64 down) {
                if(!(down&HidNpadButton_A)) return false;
                auto next=effect;
                next.cadence=effect.cadence==fb::Once?fb::EachSecond:fb::Once;
                save(next);
                return true;
            });
            list->addItem(timing);
            list->addItem(new AfterMiniHeading(tr("Rumble")));
        }
        if(scene!=fb::Running) {
            std::vector<std::string> names;
            for(auto label:motorLabels) names.emplace_back(tr(label));
            motor=choices("Rumble pattern",std::move(names));
            strength=bindBar(new Bar(tr("Rumble strength"),"",1,100,"%",nullptr,nullptr,{},"",false,false,-1,true,true));
            list->addItem(new Heading(tr("HOME light")));
        }
        if(scene==fb::Running) lights={fb::Dark,fb::Solid,fb::Breathe,fb::Slow,fb::Heart};
        else {
            lights={fb::Dark,fb::Single,fb::Twice,fb::Thrice,fb::Breathe,fb::Heart};
            if(scene==fb::Failed) lights.push_back(fb::Rapid);
        }
        std::vector<std::string> names;
        for(auto id:lights) names.emplace_back(tr(lightLabels[id]));
        lamp=choices("Light pattern",std::move(names));
        brightness=bindBar(new Bar(tr("LED brightness"),"",1,15,"",nullptr,nullptr,{},"",false,false,-1,true,true));
        speed=choices("LED speed",{tr("Very slow"),tr("Slow"),tr("Standard"),tr("Fast"),tr("Very fast")});
        if(scene!=fb::Countdown && scene!=fb::Running)
            repeat=choices("LED repeats",{"1×","2×","3×","4×","5×"});
        sync();
        frame->setContent(list);
        return frame;
    }
};
static Item *addFeedback(List *list,const omnirec::ini::Config& config) {
    Item *countdownRow=nullptr;
    auto header=new Heading(tr("Controller feedback"));
    list->addItem(header);
    for(unsigned i : {fb::Countdown,fb::Start,fb::Running,fb::Saved,fb::Cancel,fb::Failed}) {
        auto item=new AutoRow<SettingItem>(tr(sceneLabels[i]));
        if(i==fb::Countdown) countdownRow=item;
        item->setValue(effectLabel(config.controller.scenes[i]));
        item->setClickListener([i,item,header](u64 down) {
            if(!(down&HidNpadButton_A)) return false;
            if(item->isLocked) return true;
            omnirec::ini::Config cfg{};
            if(!omnirec::ini::load<omnirec::ini::OverlayFile>(cfg)) header->error(tr("Settings not saved"));
            else tsl::changeTo<FeedbackMenu>(i,cfg.controller.scenes[i],static_cast<Item*>(item),omnirec::countdown(cfg.recording.config));
            return true;
        });
        list->addItem(item);
    }
    return countdownRow;
}
