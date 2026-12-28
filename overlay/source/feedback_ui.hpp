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
static unsigned countdownPreviewData() {
    if(remotePreview) return (packet&15)==2?(packet>>11)&0xfffff:0;
    if(!previewPlayer.previewEnd) return 0;
    const auto now=uiTime();
    if(now>=previewPlayer.previewEnd) return 0;
    return (previewPlayer.total<<16)|unsigned(previewPlayer.previewEnd-now);
}
static void drawPreviewRing(Renderer *r) {
    const auto data=countdownPreviewData();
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
static fb::ProbeResult probeHomeLight(unsigned slot,u64 id) {
    if(previewPlayer.pending() || previewPlayer.device.hasLight) return fb::ProbeDeferred;
    if(!serviceIsActive(&server) && coreAbsent())
        return fb::Controller::probeLight(HidsysUniquePadId{id});
    // A live core serializes the probe with its own cues. Never fall back
    // to a local write if the service is starting, busy or out of date.
    const u64 request=fb::ProbeLight|slot;
    u32 result=0;
    if(connectServer() && R_SUCCEEDED(serviceDispatchInOut(&server,21,request,result))) {
        if(result==fb::ProbeAccepted) return fb::ProbeAccepted;
        if(result==fb::ProbeRejected) return fb::ProbeRejected;
    }
    return fb::ProbeDeferred;
}
#include "feedback_availability.hpp"
static void lockFeedback(Item *row,bool locked) {
    if(!row || row->isLocked==locked) return;
    row->isLocked=locked;
    if(locked) {
        row->setTextColor(tsl::unfocusedColor);
        row->setValueColor(tsl::unfocusedColor);
    } else {
        row->clearTextColor();
        row->clearValueColor();
    }
}
// Keep one layout and scrolling viewport for the entire value. Include
// the divider in the disabled span so identical translated names are safe.
class FeedbackItem : public SettingItem {
    fb::Effect effect{};
    unsigned caps=0;
    std::vector<std::string> dimmed;
    void refreshColors() {
        dimmed.clear();
        if(effect.motor && !(caps&fb::Controller::MotorAvailable))
            dimmed.emplace_back(std::string(tr(motorLabels[effect.motor]))+(effect.light?" · ":""));
        if(effect.light && !(caps&fb::Controller::LightAvailable))
            dimmed.emplace_back(std::string(effect.motor?" · ":"")+tr(lightLabels[effect.light]));
    }
public:
    using SettingItem::SettingItem;
    void setEffect(fb::Effect e) {
        effect=e;
        setValue(effectLabel(e));
        refreshColors();
    }
    void setCapabilities(unsigned mask) {
        if(mask==caps) return;
        caps=mask;
        refreshColors();
    }
    void drawValue(Renderer *r,s32 offset,bool clicked) override {
        if(isLocked || dimmed.empty()) return SettingItem::drawValue(r,offset,clicked);
        const auto color=(m_focused && ult::useSelectionValue)?
            (clicked?tsl::clickTextColor:tsl::selectedValueTextColor):tsl::onTextColor;
        const auto y=r->getVerticalCenterBaseline(getY(),m_listItemHeight,value.font);
        paintLine(r,value,getX()+getWidth()-19-value.width,y,color,0,97,647,true,&dimmed);
    }
};
class FeedbackMenu : public tsl::Gui {
    FeedbackAvailability hardware;
    u64 pollAt=0,pollUntil=0;
    unsigned previewSlot=0;
    unsigned scene,seconds;
    RecorderFrame *frame=nullptr;
    fb::Effect effect;
    FeedbackItem *parent;
    Item *timing=nullptr;
    Heading *title=nullptr;
    List *list=nullptr;
    // Ultrahand calls the focused element before Gui::handleInput. Check
    // ownership here so the first key from a different pad cannot edit a bar.
    template<class Slider> class FeedbackBar : public DependentBar<Slider> {
        using Base=DependentBar<Slider>;
    public:
        using Base::Base;
        FeedbackMenu *menu=nullptr;
        bool handleInput(u64 down,u64 held,const HidTouchState& touch,HidAnalogStickState l,HidAnalogStickState r) override {
            if(down) menu->input(down,false);
            return Base::handleInput(down,held,touch,l,r);
        }
        bool onTouch(tsl::elm::TouchEvent event,s32 x,s32 y,s32 px,s32 py,s32 ix,s32 iy) override {
            if(event==tsl::elm::TouchEvent::Touch) menu->input(0,true);
            return Base::onTouch(event,x,y,px,py,ix,iy);
        }
    };
    using Bar=FeedbackBar<tsl::elm::TrackBarV2>;
    using Steps=FeedbackBar<tsl::elm::NamedStepTrackBarV2>;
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
        if(motor) motor->disabled=!(hardware.caps&fb::Controller::MotorAvailable);
        lamp->disabled=!(hardware.caps&fb::Controller::LightAvailable);
        lockFeedback(timing,!hardware.caps);
        if(strength) strength->disabled=motor->disabled || !e.motor;
        brightness->disabled=lamp->disabled || !e.light;
        speed->disabled=brightness->disabled || e.light==fb::Solid;
        if(repeat) repeat->disabled=brightness->disabled;
        frame->previewEnabled=((strength && !strength->disabled) || !brightness->disabled)
            && (scene!=fb::Countdown || seconds);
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
        bar->menu=this;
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
        parent->setEffect(effect);
        title->setText(heading());
        sync();
        return true;
    }
    void tryPreview() {
        title->setText(heading());
        auto e=selection();
        if(!motor || motor->disabled) e.motor=0;
        if(lamp->disabled) e.light=0;
        const auto source=hardware.slot;
        const auto now=uiTime();
        if(!serviceIsActive(&server) && coreAbsent()) {
            remotePreview=false;
            previewPlayer.device.resetResult();
            previewPlayer.device.preview=true;
            previewPlayer.device.preferred=source;
            previewPlayer.begin(e,{},now,now+seconds*1000,true);
            return;
        }
        previewPlayer.reset(now);
        u32 rc=0;
        const u64 request=fb::request(scene,e,fb::Preview)|(u64(source)<<40);
        if(connectServer() && R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc)) && !rc) {
            remotePreview=true;
            previewSlot=source;
            pollAt=now+120;
            pollUntil=now+600;
            packetTick=0;
        } else title->error(rc==1?tr("Stop recording first"):tr("Feedback unavailable"));
    }
public:
    FeedbackMenu(unsigned i,fb::Effect e,FeedbackItem *item,unsigned n):scene(i),seconds(n),effect(e),parent(item){}
    ~FeedbackMenu() override { stopPreview(); }
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        // Ultrahand pops the page if B is unhandled. Check before switching
        // input sources, which can itself stop the preview and hide the ring.
        if((down&HidNpadButton_B) && scene==fb::Countdown) {
            if(remotePreview) menuHeartbeat(true);
            if(countdownPreviewData()) {
                stopPreview();
                return true;
            }
            return false;
        }
        const bool tapped=ult::simulatedNextPage.exchange(false);
        const bool touch=tapped || (ult::stillTouching.load() && hardware.slot!=9);
        if(down || touch) input(down,touch);
        if(!(down&HidNpadButton_Y) && !tapped) return false;
        if(frame->previewEnabled && hardware.slot) tryPreview();
        return true;
    }
    void input(u64 down,bool touch) {
        if(hardware.refreshDevices(down,touch)) refreshControls();
    }
    void refreshControls() {
        if((remotePreview && previewSlot!=hardware.slot) ||
           (previewPlayer.pending() && previewPlayer.device.preferred!=hardware.slot)) stopPreview();
        sync();
        auto focused=getFocusedElement();
        if(focused && ((motor && motor->disabled && (focused==motor || focused==strength)) ||
           (lamp->disabled && (focused==lamp || focused==brightness || focused==speed || focused==repeat)) ||
           (focused==timing && !hardware.caps))) removeFocus();
    }
    void previewFailure(unsigned result) {
        hardware.observe(result);
        if(hardware.refreshDevices()) refreshControls();
        title->error(tr("Feedback unavailable"));
    }
    void update() override {
        if(hardware.refreshDevices()) refreshControls();
        if(remotePreview && pollAt && uiTime()>=pollAt) {
            pollAt=0;
            const u64 request=fb::PreviewStatus;
            u32 rc=0;
            if(serviceIsActive(&server) && R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc))) {
                if(!rc && uiTime()<pollUntil) pollAt=uiTime()+80;
                else if(rc!=1) previewFailure(rc);
            } else title->error(tr("Feedback unavailable"));
        }
        if(!previewPlayer.pending() && !previewPlayer.device.failed) return;
        if((packet&15)>=11) { stopPreview(); return; }
        previewPlayer.advance(uiTime(),0);
        if(previewPlayer.device.failed) {
            previewFailure(previewPlayer.device.result());
            previewPlayer.device.resetResult();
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
                input(HidNpadButton_A,timing->getInputMode()!=tsl::InputMode::Controller);
                if(timing->isLocked) return true;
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
        hardware.refreshDevices();
        sync();
        frame->setContent(list);
        return frame;
    }
};
template<class Refresh> static void addFeedback(List *list,const omnirec::ini::Config& config,FeedbackItem *(&rows)[fb::Count],Refresh refresh) {
    auto header=new Heading(tr("Controller feedback"));
    list->addItem(header);
    for(unsigned i : {fb::Countdown,fb::Start,fb::Running,fb::Saved,fb::Cancel,fb::Failed}) {
        auto item=new AutoRow<FeedbackItem>(tr(sceneLabels[i]));
        rows[i]=item;
        item->setEffect(config.controller.scenes[i]);
        item->setClickListener([i,item,header,refresh](u64 down) {
            if(!(down&HidNpadButton_A)) return false;
            refresh(item->getInputMode()!=tsl::InputMode::Controller);
            if(item->isLocked) return true;
            omnirec::ini::Config cfg{};
            if(!omnirec::ini::load<omnirec::ini::OverlayFile>(cfg)) header->error(tr("Settings not saved"));
            else tsl::changeTo<FeedbackMenu>(i,cfg.controller.scenes[i],static_cast<FeedbackItem*>(item),omnirec::countdown(cfg.recording.config));
            return true;
        });
        list->addItem(item);
    }
}
