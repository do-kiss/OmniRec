#define TESLA_INIT_IMPL
#include <exception_wrap.hpp>
#include <tesla.hpp>
#include "control.h"
#include "capture_owner.h"
#include "omni_version.h"
#include "hot_update.hpp"
#include "menu.hpp"
#include "hud_language.h"
#include "history.hpp"
#include "history_delete.hpp"
#include "media_details.hpp"
#include "recovery.hpp"
#include "overlay_config.hpp"
#include "feedback_hid.hpp"
#include "timestamps.hpp"
#include <cmath>
#include <thread>
#include <cJSON.h>
#include "module_item.hpp"
#include "menu_card.hpp"
#include "record_hold.hpp"
#include "layout.hpp"
#include "timer_picker.hpp"

namespace {
using Item=tsl::elm::ListItem;
using Renderer=tsl::gfx::Renderer;
#include "controls.hpp"
static Service server{};
// All pages share the recorder timeline, including when B returns to the home page.
static u64 saveStart=0,confirmed=0,packetTick=0;
static u32 packet=0;
static bool sendMenuPixels=false;
static void menuHeartbeat(bool fast=false) {
    const auto now=uiTime();
    if(!serviceIsActive(&server)) {
        sendMenuPixels=false;
        saveStart=confirmed=packetTick=packet=0;
        return;
    }
    const auto previous=packet&15;
    const auto period=(previous>=10 || previous==2)?15u:(fast || saveStart)?25u:120u;
    if(packetTick && now-packetTick<period) return;
    packetTick=now;
    sendMenuPixels=false;
    if(R_FAILED(serviceDispatchOut(&server,31,packet))) {
        saveStart=confirmed=packet=0;
        return;
    }
    const auto scene=packet&15;
    const bool saving=scene>=5 && scene<=8;
    sendMenuPixels=(scene==0 || scene==1 || scene==2 || scene==3 || scene==4) && (packet&0x80000000u);
    if(sendMenuPixels) packet&=0x7fffffffu;
    if(!saveStart && saving && (packet&0x80000000u)) saveStart=now;
    if(!saveStart) return;
    // A fast SD flush may already have completed before the first poll.
    if(saving && scene>=6 && now-saveStart>=850 && !confirmed) confirmed=now;
    if(confirmed && now-confirmed>=1800) {
        serviceDispatch(&server,29);
    } else if(saving || (!confirmed && now-saveStart<2000)) return;
    saveStart=confirmed=packet=0;
}
static void drawSave(Renderer *r,int cx,int cy,menuCard::Panel panel,unsigned fallbackSeconds,unsigned alpha) {
    const auto now=uiTime();
    const auto scene=packet&15;
    const bool saving=scene>=5 && scene<=8;
    menuCard::draw(r,cx,cy,confirmed?scene:5,saving?(packet>>11)&0xfffff:fallbackSeconds,
                   int(now-saveStart),confirmed?int(now-confirmed):0,saving?(packet>>4)&127:alpha,panel);
}
static bool drawCountdown(Renderer *r,int x,int y,menuCard::Panel panel) {
    const auto scene=packet&15;
    if(scene<10) return false;
    // Cancellation carries its own rewind progress. Live digits carry total
    // seconds and remaining milliseconds, including any hold on the countdown.
    const auto data=scene==10?packet>>11:((packet>>24)<<16)|((packet>>11)&8191);
    menuCard::draw(r,x,y,scene,data,0,0,(packet>>4)&127,panel);
    return true;
}
static bool drawPageAnimation(Renderer *r) {
    const int x=tsl::cfg::FramebufferWidth/2,y=tsl::cfg::FramebufferHeight/2;
    if(!saveStart) return drawCountdown(r,x,y,menuCard::Panel::Page);
    r->drawRoundedRect(x-138,y-104,276,208,22,Renderer::a(tsl::Color(1,1,1,14)));
    drawSave(r,x,y,menuCard::Panel::Page,0,0);
    return true;
}
#include "locale.hpp"
static unsigned showCount;
static std::string glyph(unsigned n) {
    // Nintendo Extended's Capture glyph is outside the ordinary Npad combo table.
    if(n==omnirec::Capture) return "";
    if(!n) return tr("Off");
    std::string label=omnirec::ini::keys[n];
    ult::convertComboToUnicode(label);
    return label;
}
static std::string shortcutHoldLabel(unsigned step) {
    constexpr const char *seconds[]={"","0.5","1","1.5","2","2.5","3"};
    if(!step || step>=std::size(seconds)) return tr("Off");
    return formatLabel("{n} s",seconds[step]);
}
namespace hot=omnirec::shortcut;
static std::string keyLabel(hot::Binding b) {
    if(!b.enabled()) return tr("Off");
    std::string keys=glyph(b.key);
    if(b.trigger==hot::Long) return keys+" · "+shortcutHoldLabel(b.step);
    if(b.capture()) return keys+" · "+tr(b.taps==2?"Double tap":"Triple tap");
    return keys;
}
static std::string recordingShortcut(u32 config,u8 status) {
    const auto key=omnirec::modeOf(config),step=omnirec::holdStep(config);
    if(!key) return tr("No shortcut");
    return keyLabel({u8(key),step?hot::Long:hot::Tap,u8(step),u8(status&3)});
}
static u32 entryKeys() {
    u32 bits=0;
    if(ult::updateMenuCombos) bits|=omnirec::blockedBy(tsl::cfg::launchCombo2);
    for(const auto &entry:ult::g_entryCombos) bits|=omnirec::blockedBy(entry.first);
    return bits;
}
static u32 reserved() { return entryKeys()|omnirec::blockedBy(tsl::cfg::launchCombo); }
static constexpr const char *qualities[]={"High","Medium","Low"};
static bool connectServer() {
    if(!serviceIsActive(&server)) {
        tsl::hlp::doWithSmSession([] {
            // Atmosphère HasService avoids a blocking lookup when A is off.
            const auto name=smEncodeName("omrec");
            u8 present=0;
            if(R_SUCCEEDED(tipcDispatchInOut(smGetServiceSessionTipc(),65100,name,present)) && (present&1))
                smGetService(&server,"omrec");
        });
    }
    return serviceIsActive(&server);
}
static bool query(omnirec::Info &info) {
    if(!serviceIsActive(&server)) return false;
    if(R_FAILED(serviceDispatchOut(&server,20,info)) || !omnirec::valid(info.config)) {
        serviceClose(&server);
        return false;
    }
    return true;
}
static std::string duration(u64 seconds) {
    char buf[40];
    snprintf(buf,sizeof buf,"%02u:%02u:%02u",unsigned(seconds/3600),unsigned(seconds/60%60),unsigned(seconds%60));
    return buf;
}
static std::string sizeText(u64 bytes) {
    char buf[40];
    const bool gb=bytes>=(1ULL<<30);
    snprintf(buf,sizeof buf,"%.2f %s",double(bytes)/(gb?1073741824.:1048576.),gb?"GiB":"MiB");
    return buf;
}

namespace hist=omnirec::history;

using List=tsl::elm::List;
// A rejected setting can be far below its category heading. Keep the
// notice on the fixed byline without replacing any page's own subtitle.
struct RecordingLockNotice {
    u64 since=0,pressed=0;
    unsigned session=0;
    bool custom=false;
};
static RecordingLockNotice recordingLock;
static void warnLocked(bool custom) {
    const auto now=uiTime();
    // Repeated attempts shake again without restarting a long translation.
    if(!recordingLock.pressed || recordingLock.session!=showCount || recordingLock.custom!=custom)
        recordingLock={now,now,showCount,custom};
    else recordingLock.pressed=now;
}
static bool warnIfRecording(u32 rc) {
    if(rc!=1) return false;
    warnLocked(false);
    return true;
}
static constexpr int BylineWidth=235-85-16;
static bool drawRecordingLock(Renderer *r,int x,int y,u64 now) {
    if(!recordingLock.pressed) return false;
    const auto scene=packet&15;
    const auto age=now-recordingLock.pressed;
    static const auto stop=layout::fit(r,tr("Stop recording first"),BylineWidth,18,14);
    static const auto custom=layout::fit(r,tr("Switch to Custom"),BylineWidth,18,14);
    const auto& line=recordingLock.custom?custom:stop;
    const auto lifetime=std::max<u64>(2400,1700+layout::scrollMs(line.overflow));
    if(recordingLock.session!=showCount || age>=lifetime ||
       (!recordingLock.custom && scene==0 && packetTick>recordingLock.pressed) || (scene>=5 && scene<=10)) {
        recordingLock={};
        return false;
    }
    paintLine(r,line,x+shake(age),y,Renderer::a(errorInk()),recordingLock.since,0,97);
    return true;
}
static void drawLogo(Renderer *r,s32 left,s32 top,const menuCard::PageStatus *status=nullptr) {
    menuCard::PageLogo logo;
    const auto now=status?uiTime():0;
    if(status) {
        static menuCard::PageMotion motion;
        motion.update(status->scene,showCount,now);
        logo.prepare(motion,now);
    }
    for(unsigned y=0;y<52;++y) for(unsigned x=0;x<52;++x) {
        tsl::Color c(logo.pixel(x,y));
        if(c.a) r->setPixelBlendDst(left+20+x,top+21+y,Renderer::a(c));
    }
    const auto ink=Renderer::a(tsl::defaultTextColor);
    const int dx=r->drawString("Omni",false,left+84,top+48,32,ink).first;
    r->drawString("Rec",false,left+84+dx,top+48,32,Renderer::a(tsl::Color(15,3,4,15)));
    if(status && drawRecordingLock(r,left+85,top+72,now)) return;
    if(status && status->scene) {
        static layout::Line clock;
        static unsigned lastSeconds=~0u;
        if(lastSeconds!=status->seconds) {
            clock=layout::fit(r,duration(status->seconds),BylineWidth,18);
            lastSeconds=status->seconds;
        }
        const tsl::Color color(menuCard::mixPixel(tsl::defaultTextColor.rgba,menuCard::PauseAmber,logo.amber));
        paintLine(r,clock,left+85,top+72,Renderer::a(color),0,0,97);
    } else {
        r->drawString(std::string("v" APP_VERSION "  ·  ")+authorName,false,left+85,top+72,15,Renderer::a(tsl::bannerVersionTextColor));
    }
}

// The frame owns the second line, so a page can update it without replacing
// the fixed header, invalidating the list or moving the focus.
struct PageDetail {
    std::string text;
    tsl::Color ink=tsl::bannerVersionTextColor;
    int font=15;
};
static void setPageHeader(tsl::elm::HeaderOverlayFrame *frame,std::string title,const PageDetail* detail=nullptr) {
    frame->setHeader(new tsl::elm::CustomDrawer([title,detail](Renderer *r,s32 left,s32 top,s32 width,s32) {
        static menuCard::PageStatus status;
        status.update(packet,packetTick);
        drawLogo(r,left,top,&status);
        r->drawRect(left+235,top+15,1,66,r->aWithOpacity(tsl::topSeparatorColor));
        const int room=width-267;
        const auto line=[&](const layout::Line &f,int y,tsl::Color ink) {
            paintLine(r,f,left+235+(width-235-f.width)/2,top+y,Renderer::a(ink),0,0,97);
        };
        const bool hasDetail=detail && !detail->text.empty();
        line(layout::fit(r,title,room,26),hasDetail?44:57,tsl::defaultTextColor);
        if(hasDetail) line(layout::fit(r,detail->text,room,detail->font),72,detail->ink);
    }));
}
// Ultrahand draws the UI into a block-linear RGBA4444 surface even on
// full-colour output. Submit it before endFrame releases the borrowed slot.
static void submitMenu(Renderer *r) {
    if(!sendMenuPixels || !serviceIsActive(&server) ||
       tsl::cfg::FramebufferWidth!=448 || tsl::cfg::FramebufferHeight!=720) return;
    static u64 next=0;
    const auto now=uiTime();
    if(now<next) return;
    const void *src=r->getCurrentFramebuffer();
    if(!src) return;
    const u32 right=ult::useRightAlignment?1:0;
    constexpr size_t bytes=448*768*2;
    auto submit=[&](const void *data) {
        return serviceDispatchIn(&server,36,right,
            .buffer_attrs={SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers={{data,bytes}});
    };
    // Some GPU-backed surfaces cannot be mapped directly by IPC. Only in
    // that case use a temporary ordinary heap buffer for the duration of IPC.
    static bool stage=false;
    if(!stage && R_SUCCEEDED(submit(src))) { next=now+33; return; }
    auto copy=omnirec::tryBuffer<u8>(bytes);
    if(!copy) {
        // Drop only this menu sample. Retry direct mapping before another copy.
        stage=false; next=now+100; return;
    }
    std::memcpy(copy.get(),src,bytes);
    if(R_SUCCEEDED(submit(copy.get()))) { stage=true; next=now+50; return; }
    stage=false;
    next=now+500;
}
class Frame : public tsl::elm::HeaderOverlayFrame {
public:
    PageDetail detail;
    explicit Frame(const std::string& title,const std::string& subtitle={}):HeaderOverlayFrame(97),detail{subtitle} {
        setPageHeader(this,title,&detail);
    }
    void drawBase(Renderer *r) {
        menuHeartbeat();
        // Only home and history have a page switch in the footer.
        ult::hasNextPageButton.store(false);
        ult::nextPageWidth.store(0);
        ult::noClickableItems.store(false);
        HeaderOverlayFrame::draw(r);
    }
    void draw(Renderer *r) override {
        drawBase(r);
        drawPageAnimation(r);
        submitMenu(r);
    }
};

// Switch FS paths are relative to the mounted SD filesystem.
static constexpr const char *recordDir=ROOT+sizeof("sdmc:")-1;
static std::string recordPath(const std::string& name) {
    return std::string(recordDir)+"/"+name;
}
#include "recording_files.hpp"
static bool loadCatalog(hist::Catalog& out,bool writing,hist::Catalog& previous) {
    {
        RecordingFiles<16> files(writing);
        while(files.step(out)) {}
        if(files.failed) return false;
    }
    out.finish(&previous);
    return true;
}
static hist::DeleteCheck::Result verifyDeletion(const hist::Catalog& catalog,const hist::Selection& marks,size_t selected) {
    using Check=hist::DeleteCheck;
    Check check;
    const auto status=check.prepare(catalog.entries,marks,selected);
    if(status!=Check::Valid) return status;
    RecordingFiles<8> files;
    if(files.lowMemory()) return Check::LowMemory;
    while(files.step(check)) {}
    return files.failed?Check::ReadError:check.result();
}
static bool readWriter(std::string& group,bool& busy);
#include "recovery_sd.hpp"
#include "history_details.hpp"
#include "last_recording.hpp"
static void drawPreviewRing(Renderer *r);
class RecorderFrame : public tsl::elm::HeaderOverlayFrame {
    tsl::Gui *owner;
    const bool history;
public:
    bool previewControls=false,previewEnabled=false,timerControls=false;
    const bool* historyRightTime=nullptr;
    explicit RecorderFrame(tsl::Gui *gui,bool right=false):HeaderOverlayFrame(97),owner(gui),history(right){}
    void draw(Renderer *r) override {
        auto *focused=owner->getFocusedElement();
        const bool locked=focused && focused->isLockedFocus();
        menuHeartbeat();
        if(!r->drawGlassBackdrop()) {
            if(!ult::limitedMemory && !ult::refreshWallpaper.load() && !ult::wallpaperData.empty() && ult::correctFrameSize)
                r->drawWallpaper();
            else r->fillScreen(Renderer::a(tsl::defaultBackgroundColor));
        }
        if(ult::useBottomLine) r->drawRect(15,tsl::cfg::FramebufferHeight-73,tsl::cfg::FramebufferWidth-30,1,
                                          Renderer::a(tsl::bottomSeparatorColor));
        const auto back=history?("\uE0E6"+ult::GAP_2+tr("Multi-select"))
                               :("\uE0E1"+ult::GAP_2+ult::BACK);
        const auto select=history?(""+ult::GAP_2+(historyRightTime && *historyRightTime?tr("Size"):tr("Duration")))
                                 :(""+ult::GAP_2+ult::OK);
        const auto page=history?(""+ult::GAP_2+tr("Details")):
            timerControls?(""+ult::GAP_2+tr("Turn off timer")):
            previewControls?(""+ult::GAP_2+tr("Preview")):(""+ult::GAP_2+tr("Recordings"));
        ult::noClickableItems.store(false);
        // The history page uses the first footer touch slot for ZL.
        const auto footer=layout::footer(r,{back,select,page},tsl::cfg::FramebufferWidth-60);
        const int gap=footer.gap;
        const auto &keys=footer.keys;
        // libultrahand starts its first hit box at halfGap - 5.
        int x=30;
        ult::halfGap.store(x-gap/2+5);
        ult::backWidth.store(keys[0].width+gap);
        ult::selectWidth.store(keys[1].width+gap);
        ult::nextPageWidth.store(keys[2].width+gap);
        ult::hasNextPageButton.store(true);
        const bool touched[]={ult::touchingBack.load(),ult::touchingSelect.load(),ult::touchingNextPage.load()};
        static const std::vector<std::string> historyButtons={"","",""},yButton={""};
        for(int i=0;i<3;i++) {
            const auto& key=keys[i];
            const bool dim=(i==1 && locked) || (i==2 && previewControls && !previewEnabled);
            if(touched[i] && !dim) r->drawRoundedRect(x-gap/2+1,tsl::cfg::FramebufferHeight-72,
                key.width+gap-2,73,12,r->a(tsl::clickColor));
            if(key.overflow) r->enableScissoring(x,648,key.width,72);
            const int keyX=x-layout::offset(key.overflow,uiTime());
            r->drawStringWithColoredSections(key.text,false,(previewControls || timerControls) && i==2?yButton:history?historyButtons:tsl::s_footerSpecialChars,
                keyX,693,key.font,dim?tsl::unfocusedColor:tsl::bottomTextColor,dim?tsl::unfocusedColor:tsl::buttonColor);
            if(key.overflow) r->disableScissoring();
            x+=key.width+gap;
        }
        if(m_header) m_header->frame(r);
        if(m_contentElement) m_contentElement->frame(r);
        if(history || previewControls || timerControls) {
            const bool animating=drawPageAnimation(r);
            if(previewControls && !animating) drawPreviewRing(r);
        }
        tsl::drawEdgeSeparator(r);
        submitMenu(r);
    }
};

constexpr u64 Core=0x420000000524543AULL,Launcher=0x420000000524543BULL;
static bool processAbsent(u64 tid) {
    u64 pid=0;
    return R_VALUE(pmdmntGetProcessId(&pid,tid))==MAKERESULT(15,1);
}
static bool coreAbsent() { return processAbsent(Core); }
// Snapshot and ID come from the same recorder lock as start/stop and
// final renaming. An unavailable core is distinct from a verified shutdown.
static bool readWriterId(char (&id)[33],bool& busy) {
    id[0]=0;
    busy=false;
    if(coreAbsent()) return true;
    omnirec::Info info{};
    if(!query(info) && !(connectServer() && query(info))) return coreAbsent();
    if(info.active==1) {
        char hex[32];
        omnirec::dates::idHex(hex,info.recordingId);
        if(std::all_of(hex,hex+sizeof hex,[](char c){return c=='0';})) return false;
        std::memcpy(id,hex,sizeof hex);
        id[sizeof hex]=0;
    } else busy=info.active || info.busy;
    return true;
}
static bool readWriter(std::string& group,bool& busy) {
    char id[33];
    if(!readWriterId(id,busy)) return false;
    group=id;
    return true;
}
static const char* deletionBlock(const hist::Recording& entry) {
    char group[33];
    bool busy=false;
    if(!readWriterId(group,busy)) return tr("Cannot read status");
    if(busy || entry.parts.empty()) return tr("Wait for recording and saving to finish");
    for(const auto& part:entry.parts)
        if(group[0] && part.group==group) return tr("Wait for recording and saving to finish");
    return nullptr;
}
static bool sendSettings(u64 request,u32 &rc) {
    // Never fall back to a local write on an IPC failure. A shortcut may
    // already have started a recording while this page was open.
    rc=0;
    if(!serviceIsActive(&server)) {
        if(coreAbsent()) return omnirec::ini::saveRecording(request);
        if(!connectServer()) return false;
    }
    if(R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc))) return true;
    serviceClose(&server);
    return false;
}
#include "history_ui.hpp"
static void settingsError(Heading *heading,u32 rc,const char *fallback="Settings not saved") {
    if(!warnIfRecording(rc)) heading->error(tr(fallback));
}
#include "naming_ui.hpp"

class VisibilityMenu : public tsl::Gui {
    const u32 raw;
    u8 &mask;
public:
    VisibilityMenu(u32 config,u8& layers):raw(config),mask(layers){}
    tsl::elm::Element *createUI() override {
        using omnirec::VideoLayer;
        auto frame=new Frame(tr("Recording visibility"));
        auto list=new tsl::elm::List();
        auto add=[&](Heading *title,const char *group,VideoLayer layer,const char *key) {
            const auto bit=omnirec::layerBit(layer);
            auto item=new AutoRow<tsl::elm::ToggleListItem>(tr(key),bool(mask&bit),tr("On"),tr("Off"));
            item->setStateChangedListener([this,item,title,group,layer,bit](bool on) {
                if(bool(mask&bit)==on) return;
                u32 rc=0;
                if(!sendSettings(omnirec::layerRequest(raw,layer,on),rc) || rc) {
                    item->setState(!on);
                    settingsError(title,rc);
                    return;
                }
                mask=on?mask|bit:mask&~bit;
                title->setText(tr(group));
            });
            list->addItem(item);
        };
        auto plugins=new Heading(tr("Overlays"));
        list->addItem(plugins);
        add(plugins,"Overlays",VideoLayer::Overlays,"Other overlays");
        add(plugins,"Overlays",VideoLayer::Menu,"Record OmniRec menu");
        add(plugins,"Overlays",VideoLayer::Badge,"Recorded badge");
        auto systemTitle=new Heading(tr("System UI"));
        list->addItem(systemTitle);
        add(systemTitle,"System UI",VideoLayer::Volume,"Volume bar");
        add(systemTitle,"System UI",VideoLayer::Quick,"Quick settings");
        add(systemTitle,"System UI",VideoLayer::Power,"Power menu");
        frame->setContent(list);
        return frame;
    }
};

template<class Slider,bool Compact=true>
class DependentBar : public LocalBar<Slider> {
    using Base=LocalBar<Slider>;
public:
    using Base::Base;
    bool disabled=false;
    void layout(u16 x,u16 y,u16 w,u16 h) override {
        Base::layout(x,y,w,h);
        if constexpr(Compact) this->setBoundaries(this->getX(),this->getY(),this->getWidth(),72);
    }
    tsl::elm::Element *requestFocus(tsl::elm::Element *old,tsl::FocusDirection dir) override {
        return disabled?nullptr:Base::requestFocus(old,dir);
    }
    bool handleInput(u64 down,u64 held,const HidTouchState& touch,HidAnalogStickState l,HidAnalogStickState r) override {
        return !disabled && Base::handleInput(down,held,touch,l,r);
    }
    bool onTouch(tsl::elm::TouchEvent event,s32 x,s32 y,s32 px,s32 py,s32 ix,s32 iy) override {
        return !disabled && Base::onTouch(event,x,y,px,py,ix,iy);
    }
    void draw(Renderer *r) override {
        if(!disabled) return Base::draw(r);
        const int x=this->barX(),y=this->barCenterY(),w=this->barWidth();
        const auto grey=tsl::unfocusedColor;
        r->drawUniformRoundedRect(x,y-3,w,7,Renderer::a(tsl::trackBarEmptyColor));
        const auto index=this->getIndex();
        const auto steps=this->m_numSteps-1;
        std::string value;
        if constexpr(std::is_same_v<Slider,tsl::elm::NamedStepTrackBarV2>) {
            value=this->m_stepDescriptions[index];
            for(int i=0;i<=steps;i++) r->drawRect(x+w*i/steps,y-9,1,8,Renderer::a(tsl::trackBarEmptyColor));
        } else value=std::to_string(this->getProgress())+this->m_units;
        r->drawCircle(x+w*index/steps,y,13,true,Renderer::a(grey));
        const auto right=int(this->getWidth())-17-layout::width(r,value,16);
        paintLine(r,layout::fit(r,this->m_labelShown,right-x-12,16),x,this->getY()+30,grey);
        r->drawString(value,false,right,this->getY()+30,16,grey);
    }
};
using OpacityBar=DependentBar<tsl::elm::TrackBarV2,false>;
#include "feedback_ui.hpp"
#include "shortcuts_ui.hpp"
class IndicatorsMenu : public tsl::Gui {
    u32 &config,&countAlpha;
    Heading *notice;
    tsl::elm::TrackBarV2 *delay,*place;
    OpacityBar *alpha,*countBar;
    std::vector<std::string> slots{tr("Off"),tr("Top left"),tr("Top center"),tr("Top right"),tr("Bottom left"),tr("Bottom center"),tr("Bottom right")};
    std::vector<std::string> delaySteps{tr("Off"),formatLabel("{n} s","1"),formatLabel("{n} s","2"),formatLabel("{n} s","3"),formatLabel("{n} s","4"),formatLabel("{n} s","5")};
    FeedbackAvailability hardware;
    FeedbackItem *rows[fb::Count]{};
    FeedbackSwitch *feedbackSwitch=nullptr;
    fb::Mode feedbackMode=fb::Mode::Off;
    fb::Profile custom{};
    void updateCountdownRow(unsigned seconds) {
        countBar->disabled=seconds==0;
        const bool off=feedbackMode==fb::Mode::Off;
        for(unsigned i=0;i<fb::Count;i++) {
            if(!rows[i]) continue;
            rows[i]->setCapabilities(hardware.caps);
            const bool unavailable=!hardware.caps || (fb::isLoop(i) && !(hardware.caps&fb::Controller::LightAvailable));
            lockFeedback(rows[i],(i==fb::Countdown && !seconds) || (!off && unavailable));
        }
    }
    void showFeedback(fb::Mode mode) {
        feedbackMode=mode;
        const bool off=mode==fb::Mode::Off;
        feedbackSwitch->showMode(mode);
        const auto profile=fb::effective(mode,custom);
        for(unsigned i=0;i<fb::Count;++i) rows[i]->setEffect(profile.scenes[i],off);
        if(!off) hardware.refreshDevices(HidNpadButton_A,Item::getInputMode()!=tsl::InputMode::Controller,true);
        updateCountdownRow(omnirec::countdown(config));
    }
    void addFeedback(List *list,const omnirec::ini::Config& cfg) {
        custom=cfg.controller;
        auto header=new Heading(tr("Rumble and light"));
        list->addItem(header);
        feedbackSwitch=new FeedbackSwitch(tr("Controller feedback"));
        feedbackSwitch->setClickListener([this,header](u64 down) {
            if(!(down&HidNpadButton_A)) return false;
            const auto next=fb::nextMode(feedbackMode);
            u32 rc=0;
            if(!sendSettings(fb::modeRequest(next),rc) || rc) {
                settingsError(header,rc);
                return true;
            }
            recordingLock={};
            header->setText(tr("Rumble and light"));
            showFeedback(next);
            return true;
        });
        list->addItem(feedbackSwitch);
        list->addItem(new tsl::elm::CustomDrawer([](Renderer*,s32,s32,s32,s32){}),layout::afterFocus);
        for(unsigned i : {fb::Countdown,fb::Start,fb::Running,fb::Pause,fb::Paused,fb::Resume,fb::Saved,fb::Cancel,fb::Failed}) {
            auto item=rows[i]=new FeedbackItem(tr(sceneLabels[i]));
            item->setClickListener([this,i,item](u64 down) {
                if(!(down&HidNpadButton_A)) return false;
                if(feedbackMode==fb::Mode::Off) { feedbackSwitch->rejectEdit(); return true; }
                if(hardware.refreshDevices(HidNpadButton_A,item->getInputMode()!=tsl::InputMode::Controller))
                    updateCountdownRow(delay->getIndex());
                if(item->isLocked) return true;
                auto slot=feedbackMode==fb::Mode::Custom?&custom.scenes[i]:nullptr;
                tsl::changeTo<FeedbackMenu>(i,item,omnirec::countdown(config),slot,feedbackSwitch);
                return true;
            });
            list->addItem(item);
        }
        showFeedback(cfg.feedbackMode);
    }
    void refresh() {
        updateCountdownRow(omnirec::countdown(config));
        delay->setValueAndIndex(omnirec::countdown(config));
        alpha->setValueAndIndex(omnirec::transparency(config));
        countBar->setValueAndIndex(countAlpha);
        place->setValueAndIndex(omnirec::capsuleStep(config));
        alpha->disabled=!omnirec::capsuleStep(config);
        notice->setText(tr("On-screen cues"));
    }
    void save(u32 raw,u32 nextCount=101) {
        if(nextCount==101) nextCount=countAlpha;
        u32 rc=0;
        if(!sendSettings(omnirec::updateRequest(raw,nextCount),rc) || rc) {
            refresh();
            settingsError(notice,rc);
            return;
        }
        config=raw;
        countAlpha=nextCount;
        refresh();
    }
public:
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const bool touch=ult::stillTouching.load() && hardware.slot!=9;
        if(feedbackMode!=fb::Mode::Off && (down || touch) && hardware.refreshDevices(down,touch))
            updateCountdownRow(delay->getIndex());
        return false;
    }
    void update() override {
        if(feedbackMode!=fb::Mode::Off && hardware.refreshDevices()) updateCountdownRow(delay->getIndex());
    }
    IndicatorsMenu(u32 &value,u32 &percent):config(value),countAlpha(percent) {}
    ~IndicatorsMenu() override { if(recordingLock.custom) recordingLock={}; }
    tsl::elm::Element *createUI() override {
        auto frame=new Frame(tr("Visuals and haptics"));
        auto list=new List();
        notice=new Heading(tr("On-screen cues"));
        list->addItem(notice);
        delay=new LocalBar<tsl::elm::NamedStepTrackBarV2>(tr("Countdown"),"",delaySteps,
            nullptr,nullptr,{},"",true,true);
        auto percent=[](const char *label) {
            return new OpacityBar(label,"",0,100,"%",nullptr,nullptr,{},"",false,false,-1,true,true);
        };
        countBar=percent(tr("Countdown transparency"));
        alpha=percent(tr("Badge transparency"));
        auto bind=[this,list](tsl::elm::TrackBarV2 *bar) {
            bar->setSimpleCallback([this,bar](s16 value,s16) {
                if(bar==delay) updateCountdownRow(value);
                if(bar==place) alpha->disabled=!value;
                if((bar==alpha && alpha->disabled) || (bar==countBar && countBar->disabled)) return;
                if(!bar->isFinalUpdate()) return;
                if(bar==countBar) {
                    if(u32(value)!=countAlpha) save(config,value);
                } else {
                    const auto raw=bar==delay?omnirec::withCountdown(config,value):
                                   bar==place?omnirec::withCapsuleStep(config,value):
                                              omnirec::withTransparency(config,value);
                    if(raw!=config) save(raw);
                }
            });
            list->addItem(bar);
        };
        bind(delay);
        bind(countBar);
        place=new LocalBar<tsl::elm::NamedStepTrackBarV2>(tr("Recording badge"),"",slots,
            nullptr,nullptr,{},"",true,true);
        bind(place);
        bind(alpha);

        omnirec::ini::Config cfg{};
        refresh();
        if(omnirec::ini::inspect<omnirec::ini::OverlayFile>(cfg)) addFeedback(list,cfg);
        else notice->error(tr("Cannot read settings"));
        frame->setContent(list);
        return frame;
    }
};
class Settings : public tsl::Gui {
    Item *quality,*resolution,*rate,*sound,*naming,*format,*visibility;
    hot::Set bindings{};
    bool mp4;
    u8 captureStatus,gapStep,layers,lastLayers=255;
    Heading *notice;
    u32 countAlpha,config;
    void refresh() {
        const auto rule=omnirec::naming(config);
        visibility->setValue(std::to_string(__builtin_popcount(layers))+" / "+std::to_string(omnirec::LayerCount));
        format->setValue(mp4?".mp4":".mkv");
        static constexpr const char *shortBases[]={"Start","End","Length","Range"};
        static_assert(std::size(shortBases)==omnirec::names::Bases);
        naming->setValue(std::string(tr(shortBases[omnirec::names::basis(rule)]))+" · "+
                         tr(nameStyles[omnirec::names::style(rule)]));
        quality->setValue(tr(qualities[config&3]));
        resolution->setValue(config&4?"1080p":"720p");
        rate->setValue(config&128?"30 FPS":"60 FPS");
        sound->setValue(config&8?tr("Off"):tr("On"));
        notice->setText(tr("Recording and saving"));
    }
    void save(u32 raw,u32 nextCount=101,bool toggleFormat=false) {
        if(nextCount==101) nextCount=countAlpha;
        u32 rc=0;
        if(!sendSettings(toggleFormat?omnirec::formatRequest(raw,!mp4):omnirec::updateRequest(raw,nextCount),rc) || rc) {
            refresh();
            settingsError(notice,rc);
            return;
        }
        if(toggleFormat) mp4=!mp4;
        countAlpha=nextCount;
        config=raw;
        refresh();
    }
public:
    u32 last=~0u;
    void update() override { if(last!=config || lastLayers!=layers) { last=config; lastLayers=layers; refresh(); } }
    Settings(u32 value,u32 percent,bool useMp4,u8 status,u8 step,u8 mask):mp4(useMp4),captureStatus(status),gapStep(step),layers(mask),countAlpha(percent),config(value) {}
    tsl::elm::Element *createUI() override {
        auto frame=new Frame(tr("Recording settings"));
        auto list=new tsl::elm::List();
        auto row=[&](const char *title,unsigned id) {
            Item* item;
            if(id==7 || id==9) item=new SubmenuRow(title);
            else item=new AutoRow<SettingItem>(title);
            item->setClickListener([this,id](u64 buttons) {
                if(!(buttons&HidNpadButton_A)) return false;
                if(id==0) save((config&~3u)|((config&3)+1)%3);
                if(id==1) save(config^4);
                if(id==2) save(config^8);
                if(id==3) tsl::changeTo<Shortcuts>(config,bindings,captureStatus,gapStep);
                if(id==4) save(config^128);
                if(id==7) tsl::changeTo<NamingMenu>(config,mp4);
                if(id==8) save(config,countAlpha,true);
                if(id==9) tsl::changeTo<VisibilityMenu>(config,layers);
                if(id==10) tsl::changeTo<IndicatorsMenu>(config,countAlpha);
                return true;
            });
            list->addItem(item);
            return item;
        };
        list->addItem(new Heading(tr("Video and audio")));
        quality=row(tr("Quality"),0);
        resolution=row(tr("Max resolution"),1);
        rate=row(tr("Max frame rate"),4);
        sound=row(tr("Record audio"),2);
        visibility=row(tr("Recording visibility"),9);
        notice=new Heading(tr("Recording and saving"));
        list->addItem(notice);
        row(tr("Shortcuts"),3)->setValue(ult::DROPDOWN_SYMBOL);
        row(tr("Visuals and haptics"),10)->setValue(ult::DROPDOWN_SYMBOL);
        naming=row(tr("File naming"),7);
        format=row(tr("File format"),8);
        omnirec::ini::Config cfg{};
        const bool loaded=omnirec::ini::inspect<omnirec::ini::OverlayFile>(cfg);
        if(loaded) bindings=cfg.recording.bindings;
        auto debugTitle=new Heading(tr("Debug"));
        list->addItem(debugTitle);
        auto logging=new AutoRow<tsl::elm::ToggleListItem>(tr("Runtime log"),loaded && cfg.logging,tr("On"),tr("Off"));
        logging->setStateChangedListener([debugTitle,logging](bool on) {
            u32 rc=0;
            const u64 request=on?omnirec::ini::LogOn:omnirec::ini::LogOff;
            if(!sendSettings(request,rc) || rc) {
                logging->setState(!on);
                settingsError(debugTitle,rc);
            } else debugTitle->setText(tr("Debug"));
        });
        list->addItem(logging);

        refresh();
        frame->setContent(list);
        return frame;
    }
};

static void drawBrand(Renderer *r,s32 left,s32 top,s32 width,s32) {
    recordingLock={};
    drawLogo(r,left,top);
    static u64 tick=0,available=0;
    static bool valid=false;
    static char text[96];
    const u64 now=armGetSystemTick();
    if(!tick || now-tick>=armGetSystemTickFreq()) {
        tick=now;
        u64 total=0,used=0;
        valid=R_SUCCEEDED(svcGetSystemInfo(&total,SystemInfoType_TotalPhysicalMemorySize,INVALID_HANDLE,2))
           && R_SUCCEEDED(svcGetSystemInfo(&used,SystemInfoType_UsedPhysicalMemorySize,INVALID_HANDLE,2))
           && total && used<=total;
        available=valid?total-used:0;
        const bool gb=available>=(1ULL<<30);
        const double value=double(available)/(gb?1073741824.:1048576.);
        if(valid) snprintf(text,sizeof text,"%.*f %s %s",value>=1000?0:value>=100?1:value>=10?2:3,value,gb?"GB":"MB",ult::FREE.c_str());
        else snprintf(text,sizeof text,"—");
    }
    const auto color=!valid?tsl::bannerVersionTextColor:available>=(9ULL<<20)?tsl::healthyRamTextColor:
                     available>=(5ULL<<20)?tsl::neutralRamTextColor:tsl::badRamTextColor;
    // Widget geometry and theme handling adapted from ovl-sysmodules.
    r->drawRect(left+235, top+15, 1, 66, r->aWithOpacity(tsl::topSeparatorColor));

    if (!ult::hideWidgetBackdrop) {
        if (!ult::hideWidgetBorder) {
            r->drawUniformRoundedRect(
                left+246, top+16,
                (ult::extendedWidgetBackdrop ? width - 255 : width - 215) - 2,
                64, r->a(tsl::widgetBackdropColor)
            );
        } else {
            r->drawUniformRoundedRect(
                left+245, top+15,
                (ult::extendedWidgetBackdrop ? width - 255 : width - 215),
                66, r->a(tsl::widgetBackdropColor)
            );
        }
    }
    if (!ult::hideWidgetBorder) {
        // Mirror drawWidget()'s animated colour-wheel border: identical anchor
        // colours, 10s rotation and reverseFlow=false, gated by the same
        // ult::dynamicWidgetBorder toggle. When that's off, &w2 -> nullptr and
        // the border is the plain widgetBorderColor exactly as before.
        const tsl::Switch2Wheel w2 = tsl::makeSwitch2Wheel(
            tsl::s2WidgetBorderColor1,      // anchor[0] UR -- fixed peak
            tsl::s2WidgetBorderColor2,      // anchor[2] LL -- fixed peak
            tsl::s2WidgetBorderColor3,      // anchor[1] LR -- hero bright
            tsl::s2WidgetBorderColor3Deep,  // anchor[1] LR -- hero deep
            tsl::s2WidgetBorderColor4,      // anchor[3] UL -- hero bright
            tsl::s2WidgetBorderColor4Deep,  // anchor[3] UL -- hero deep
            10.0,
            false
        );
        r->drawUniformRoundedRectBorder(
            left+245, top+15,
            (ult::extendedWidgetBackdrop ? width - 255 : width - 215),
            66, 3, r->a(tsl::widgetBorderColor),
            ult::dynamicWidgetBorder ? &w2 : nullptr
        );
    }

    auto line=[&](const char *str,int baseline,tsl::Color c) {
        auto f=layout::fit(r,str,width-272,20);
        const int x=ult::centerWidgetAlignment?245+(width-255-f.width)/2:width-f.width-25;
        paintLine(r,f,left+x,top+baseline,c,0,0,97);
    };
    line(ult::SYSTEM_RAM.c_str(),45,tsl::headerTextColor);
    line(text,67,color);
}

static std::string moduleLabel() {
    std::string label=tr("sys-module");
    FILE *f=fopen("sdmc:/atmosphere/contents/420000000524543B/toolbox.json","rb");
    if(!f) return label;
    static char data[4097];
    const size_t count=fread(data,1,sizeof data,f);
    const bool valid=count && count<sizeof data && !ferror(f);
    fclose(f);
    if(!valid) return label;
    data[count]=0;
    auto *meta=cJSON_ParseWithLength(data,count);
    if(meta) {
        auto *version=cJSON_GetObjectItemCaseSensitive(meta,"version");
        auto *tid=cJSON_GetObjectItemCaseSensitive(meta,"tid");
        if(cJSON_IsString(tid) && !strcmp(tid->valuestring,"420000000524543B") &&
           cJSON_IsString(version) && version->valuestring[0] && strlen(version->valuestring)<=24)
            label+=ult::DIVIDER_SYMBOL+std::string(version->valuestring);
        cJSON_Delete(meta);
    }
    return label;
}

// Fit four standard Ultrahand rows and the list padding in the home viewport.
constexpr int recordingHeadingHeight=34,controlsHeadingHeight=33+layout::afterFocus;
static_assert(menuCard::HomeHeight+recordingHeadingHeight+controlsHeadingHeight+
              4*tsl::style::ListItemDefaultHeight+7<=720-97-73-9);
class HomeHeading : public Heading {
    const int height;
public:
    explicit HomeHeading(const char *title,int h=controlsHeadingHeight):Heading(title),height(h){}
    void layout(u16,u16,u16,u16) override {
        setBoundaries(getX(),getY(),getWidth(),height);
    }
};
// Keep the Y hint stationary when a locked background toggle rejects A.
class ControlsHeading : public HomeHeading {
    tsl::Gui *owner;
    Item *module;
    layout::Row labels{};
    int measuredWidth=0;
    bool wasLocked=false;
    unsigned shown=0;
    u64 deniedSince=0;
public:
    ControlsHeading(tsl::Gui *gui,Item *item):HomeHeading(tr("Controls")),owner(gui),module(item) {}
    void denied() {
        if(!module->isLockedFocus()) return;
        deniedSince=uiTime();
        shown=showCount;
    }
    void draw(Renderer *r) override {
        if(owner->getFocusedElement()!=module) {
            deniedSince=0;
            return HomeHeading::draw(r);
        }
        const bool locked=module->isLockedFocus();
        const int room=int(getWidth())-24;
        if(room!=measuredWidth || wasLocked!=locked) {
            measuredWidth=room;
            wasLocked=locked;
            labels=layout::row(r,std::string(tr("Controls   Auto-start"))+ult::DIVIDER_SYMBOL,
                               std::string(" ")+tr(locked?"Locked":"Toggle"),room,16,16,locked?8:0);
        }
        const auto age=deniedSince?uiTime()-deniedSince:0;
        if(!locked || shown!=showCount || age>=360) deniedSince=0;
        const int x=getX()+21,y=getBottomBound()-16;
        const auto separator=r->aWithOpacity(tsl::headerSeparatorColor);
        if(ult::useSwitch2Style) r->drawRoundedRectSingleThreaded(getX()+7,y-17,4,22,1,separator);
        else r->drawRect(getX()+7,y-17,4,22,separator);
        const auto &prefix=labels.left;
        if(prefix.overflow) r->enableScissoring(x,y-22,prefix.width,32);
        const int scroll=prefix.overflow?layout::offset(prefix.overflow,uiTime()):0;
        r->drawStringWithColoredSections(prefix.text,false,tsl::s_dividerSpecialChars,x-scroll,y,
                                         prefix.font,tsl::headerTextColor,tsl::textSeparatorColor);
        if(prefix.overflow) r->disableScissoring();
        // Four pixels per side keep the moving glyph clear of the divider.
        const int dx=deniedSince?std::clamp(shake(age),-4,4):0;
        paintLine(r,labels.right,x+prefix.width+(locked?4:0)+dx,y,
                  deniedSince?Renderer::a(errorInk()):tsl::headerTextColor);
    }
};
#include "stop_timer.hpp"
class RecordingHeading : public HomeHeading {
    tsl::Gui *owner;
    Item *action;
    enum Hint { None,Start,Cancel,Stop };
    Hint available=None,last=None;
public:
    RecordingHeading(tsl::Gui *gui,Item *button)
        :HomeHeading(tr("Recording"),recordingHeadingHeight),owner(gui),action(button) {}
    void sync(const omnirec::Info& info,bool enabled) {
        available=!enabled?None:info.active==2?Cancel:info.active?Stop:Start;
    }
    void draw(Renderer* r) override {
        const bool focused=owner->getFocusedElement()==action;
        const auto hint=focused && !action->isLocked && !saveStart?available:None;
        if(hint!=last) {
            last=hint;
            std::string title=tr("Recording");
            if(hint!=None) {
                title+="  ";
                title+=tr(hint==Start?"Hold  to start":hint==Cancel?"Hold  to cancel":"Hold  to stop");
            }
            setText(title);
        }
        HomeHeading::draw(r);
    }
};
static bool running(u64 tid) {
    u64 pid=0;
    return R_SUCCEEDED(pmdmntGetProcessId(&pid,tid)) && pid;
}
// Both home controls reserve the same icon width and text gap.
constexpr int homeIconCenter=19+9,homeIconInset=18+10;
class StopTimerRow : public SubmenuRow {
    unsigned displayed=0;
    bool counting=false;
public:
    StopTimerRow():SubmenuRow(tr("Stop timer"),tr("Off")) { setValue(tr("Off"),true); }
    void sync(unsigned limit,bool running,u64 elapsed) {
        const bool live=limit && running;
        const auto seconds=omnirec::timer::shown(limit,live,elapsed);
        if(counting==live && displayed==seconds) return;
        if(counting!=live) setSubmenuTitle(tr(live?"Timer left":"Stop timer"));
        counting=live;
        displayed=seconds;
        // A timer reaching zero is still armed until saving starts.
        setValue(limit?duration(seconds):tr("Off"),!limit);
        if(limit) setValueColor(tsl::Color(menuCard::PauseAmber));
        else clearValueColor();
    }
    void draw(Renderer* r) override {
        drawSubmenu(r,homeIconInset,!isLocked);
        const auto ink=m_flags.m_hasCustomValueColor?m_customValueColor:tsl::offTextColor;
        menuCard::drawStopwatch(r,getX()+homeIconCenter,getY()+m_listItemHeight/2,ink);
    }
};
using RecordRow=AutoRow<Item,false,12>;
class RecordButton : public RecordRow {
    layout::Row labels{};
    int measuredWidth=0;
    s32 valueReservedWidth(Renderer* r) override {
        if(!measuredWidth || m_value.empty() || m_flags.m_hasCustomValueColor)
            return Item::valueReservedWidth(r);
        return labels.right.width+66;
    }
    omnirec::RecordHold hold;
    bool touching=false;
    unsigned shown=0;
    u64 deniedSince=0;
    bool cancelHeld=false;
    void setCancelHeld(bool down) {
        if(cancelHeld==down) return;
        cancelHeld=down;
        if(serviceIsActive(&server)) {
            const u32 event=down?5:6;
            serviceDispatchIn(&server,28,event);
        }
    }
    void drawValue(Renderer* r,s32 offset,bool clicked) override {
        if(!m_flags.m_hasCustomValueColor && !m_value.empty() && measuredWidth && labels.right.font<20) {
            const auto& v=labels.right;
            const auto ink=m_focused && ult::useSelectionValue
                ? (clicked?tsl::clickTextColor:tsl::selectedValueTextColor)
                : (faintValue()?tsl::offTextColor:tsl::onTextColor);
            paintLine(r,v,getX()+getWidth()-19-v.width,
                      r->getVerticalCenterBaseline(getY(),m_listItemHeight,v.font),ink);
            return;
        }
        if(!deniedSince || !m_flags.m_hasCustomValueColor || uiTime()-deniedSince>=360)
            return Item::drawValue(r,offset,clicked);
        const int y=r->getVerticalCenterBaseline(getY(),m_listItemHeight,20);
        r->drawString(m_value,false,getX()+m_maxWidth+47+shake(uiTime()-deniedSince),y,20,errorInk());
    }
public:
    enum class Icon { None, Start, Cancel, Stop };
    Icon icon=Icon::Start;
    bool touchHeld() const { return touching; }
    RecordButton():RecordRow(tr("Start recording")) { enableTouchHolding(); }

    bool onClick(u64 keys) override {
        // ListItem also synthesizes A on tap. Only a completed hold may
        // reach its normal click listener and completion feedback.
        if(keys&KEY_A) return true;
        return Item::onClick(keys);
    }
    bool advance(u64 down,u64 held,bool focused,unsigned command) {
        if(shown!=showCount) {
            setCancelHeld(false);
            shown=showCount;
            hold={};
            touching=false;
        }
        const bool touch=isTouchHolding() && getInputMode()!=tsl::InputMode::TouchScroll;
        const bool button=(held&ALL_KEYS_MASK)==KEY_A;
        const bool pressed=touch ? !touching : button && (down&KEY_A);
        if(pressed && focused && isLocked && m_flags.m_hasCustomValueColor)
            deniedSince=uiTime();
        if(touching!=touch) { setCancelHeld(false); hold={}; }
        touching=touch;
        const u64 now=ult::nowNs();
        if(hold.update(now,focused && !isLocked?command:0,pressed,touch || button,
                       touch?m_touchStartTime_ns:now)) {
            if(touch) resetTouchHold();
            // Complete (4) must reach the core before any release.
            cancelHeld=false;
            Item::onClick(KEY_A);
            return true;
        }
        setCancelHeld(hold.command==4);
        return hold.command!=0;
    }
    void draw(Renderer *r) override {
        // libultrahand's drawHoldProgress is launcher-only. Use the same
        // theme colour, dimensions and left-to-right reveal for both styles.
        if(hold.fill>0 && shown==showCount) {
            const auto color=Renderer::aWithOpacity(tsl::progressColor);
            if(ult::useSwitch2Style) {
                const int x=getX()-3,y=getY(),w=getWidth()+6,h=getHeight()+1;
                const int filled=int(w*hold.fill);
                if(filled>0) {
                    r->enableScissoring(x,y,filled,h);
                    r->drawRoundedRect(x,y,w,h,7,color);
                    r->disableScissoring();
                }
            } else r->drawRectAdaptive(getX()+4,getY(),int((getWidth()-8)*hold.fill),getHeight(),color);
        }
        // Measure before AutoRow temporarily hides the title. Keep 19 px margins
        // and a 12 px gap, and reuse the result while the displayed text is stable.
        const int inset=icon==Icon::None?0:homeIconInset;
        const int w=getWidth()-inset;
        if(w!=measuredWidth || labels.left.text!=m_text_clean || labels.right.text!=m_value) {
            measuredWidth=w;
            labels=layout::row(r,m_text_clean,m_value,w-38,23,20);
            m_maxWidth=0;
        }
        RecordRow::drawInset(r,inset);
        if(!inset) return;
        const int cx=getX()+homeIconCenter,cy=getY()+m_listItemHeight/2;
        const auto ink=isLocked?tsl::offTextColor:tsl::Color(15,3,4,15);
        if(icon==Icon::Cancel) menuCard::drawCancel(r,cx,cy,ink);
        else if(icon==Icon::Start) r->drawUniformRoundedRect(cx-9,cy-9,18,18,Renderer::a(ink));
        else r->drawRoundedRect(cx-8,cy-8,16,16,2,Renderer::a(ink));
    }
};

class Menu : public tsl::Gui {
    RecordButton *action;
    StopTimerRow *timerRow=nullptr;
    RecordingHeading *recordTitle;
    menuCard::TimerIcon timerIcon;
    Item *options;
    AutoStartToggleListItem *module=nullptr;
    std::string moduleName,liveVersion,updateStatus;
    bool previous=false,restartAfterExit=false,attemptedRestart=false;
    bool updateError=false;
    u64 nextPackageCheck=0;
    bool packagesReady=false;
    std::thread launchWorker;
    std::atomic<int> launchResult{0};
    void refreshModule() {
        const bool enabled=online && info.enabled;
        const auto boot=omnirec::bootState();
        const bool automatic=boot==omnirec::BootState::On;
        module->isLocked=restartAfterExit || starting || (absent && conflict!=CaptureFree) || (online?bool(info.active || info.busy):!absent);
        if(boot==omnirec::BootState::Error) module->setTextColor(errorInk());
        else module->clearTextColor();
        const auto label=!liveVersion.empty() && !absent?
            std::string(tr("sys-module"))+ult::DIVIDER_SYMBOL+liveVersion:moduleName;
        module->setText(boot==omnirec::BootState::Error?tr("Cannot read auto-start"):starting?tr("Starting module…"):label);
        module->setValue(std::string(automatic?"":"")+tr(enabled?"On":"Off"),!enabled);
        module->setRunning(enabled);
        module->setAutoStart(automatic);
    }
    std::string diagnostic;
    bool starting=false,absent=false;
    CaptureOwner conflict=CaptureFree;
    u64 noticeUntil=0,shakeStart=0;
    bool messageError=false,diagnosticError=false;
    std::string previousStatus;
    LastRecording last;
    bool readOfflineTimer=false;
    enum class StatusHint { None,Last,Current,Pause,Resume };
    StatusHint shownHint=StatusHint::None;
    int hintWidth=0;
    layout::Line statusHint{};
    omnirec::PauseGesture pauseGesture{};
    unsigned pauseShown=0;
    std::string idleError;
    u64 idleErrorUntil=0;
    u64 statusSince=0;
    void notice(const char *msg,bool error=true) {
        messageError=error;
        statusSince=clockMs();
        message=msg;
        noticeUntil=armGetSystemTick()+armNsToTicks(2500000000ULL);
    }
    void switchBackground(bool enable,bool upgrade=false) {
        // All starts go through the same managed B process as ovl-sysmodules.
        if(online && !enable) {
            u32 raw=enable,rc=0;
            if(R_FAILED(serviceDispatchInOut(&server,25,raw,rc))) {
                serviceClose(&server);
                verified=previous=online=false;
                connectingSince=0;
                notice(tr("Module connection failed"));
            } else if(rc) notice(tr("Wait for recording and saving to finish"));
            else {
                restartAfterExit=upgrade;
                info.enabled=enable;
                message.clear();
                info.connections=0;
            }
        } else if(enable && (online || absent)) {
            if(previous) {
                // Enabling a parked old A would simply revive its old code.
                restartAfterExit=true;
                refreshModule();
                next=0;
                return;
            }
            if(running(Launcher)) { next=0; return; }
            if(!running(0x420000000524543CULL)) {
                notice(tr("Restart Switch to replace the old launcher"));
                return;
            }
            starting=true;
            absent=false;
            message.clear();
            diagnostic=tr("Starting module…");
            launchWorker=std::thread([this] {
                bool ok=false;
                if(R_SUCCEEDED(pmshellInitialize())) {
                    NcmProgramLocation location{};
                    location.program_id=Launcher;
                    location.storageID=NcmStorageId_None;
                    u64 pid=0;
                    ok=R_SUCCEEDED(pmshellLaunchProgram(0,&location,&pid));
                    pmshellExit();
                }
                launchResult.store(ok?1:-1);
            });
        }
        refreshModule();
        next=0;
    }
    omnirec::Info info{};
    u64 next=0,connectingSince=0;
    unsigned seen=0;
    bool verified=false,online=false,haveSnapshot=false;
    bool showSnapshot() const { return online || (haveSnapshot && !absent && !verified); }
    bool requestPending=false;
    u64 requestUntil=0;
    std::string message;
    void settleRequest() {
        // Notices can be renewed or scrolled. They never extend a start request.
        if(requestPending && (armGetSystemTick()>=requestUntil || (online && info.active))) {
            requestPending=false;
            if(!messageError) { noticeUntil=0; message.clear(); }
        }
        if(!requestPending && !saveStart && online && !info.active &&
           messageError && message==tr("Wait for recording and saving to finish")) {
            noticeUntil=0;
            message.clear();
            messageError=false;
        }
    }
    bool refreshForInput() {
        next=0;
        if(!online) return true;
        // Scene 5 is the actual flush. The following result animation can be
        // acknowledged on demand, even before its normal display time expires.
        packetTick=0;
        menuHeartbeat(true);
        const auto scene=packet&15;
        if(scene==5) {
            notice(tr("Wait for recording and saving to finish"));
            return false;
        }
        if(saveStart && scene>=6 && scene<=8) {
            if(R_FAILED(serviceDispatch(&server,29))) {
                notice(tr("Cannot read status"));
                return false;
            }
            saveStart=confirmed=packetTick=packet=0;
        }
        omnirec::Info fresh{};
        if(!query(fresh)) {
            notice(tr("Cannot read status"));
            return false;
        }
        info=fresh;
        if(info.enabled) starting=false;
        settleRequest();
        if(saveStart || requestPending) {
            notice(tr("Wait for recording and saving to finish"));
            return false;
        }
        return true;
    }
    void checkVersion() {
        if(seen!=showCount || !connectingSince) {
            seen=showCount;
            moduleName=moduleLabel();
            connectingSince=armGetSystemTick();
            verified=previous=false;
            liveVersion.clear();
        }
        if(verified || previous) return;
        conflict=CaptureFree;
        diagnosticError=false;
        if(connectServer()) {
            const u64 combos=u32(tsl::cfg::launchCombo)|(u64(entryKeys())<<32);
            u64 value=0;
            if(R_SUCCEEDED(serviceDispatchInOut(&server,30,combos,value))) {
                char version[sizeof(value)+1]={};
                memcpy(version,&value,sizeof(value));
                liveVersion=version;
                verified=!strcmp(version,OMNI_VERSION);
                previous=omnirec::update::supportsReload(version);
                absent=false;
                if(verified) restartAfterExit=false;
                if(!verified) {
                    starting=false;
                    diagnosticError=true;
                    diagnostic=formatLabel("Module v{n} · Version mismatch",version);
                }
                return;
            }
            serviceClose(&server);
        }
        absent=coreAbsent() && processAbsent(Launcher);
        if(absent) {
            liveVersion.clear();
            tsl::hlp::doWithSmSession([this] {
                conflict=captureOwner(running(FRAME_TAP_CORE) || running(FRAME_TAP_LAUNCHER));
            });
            diagnostic=conflict==CaptureFrameTap?tr("Conflict: Frame Tap is using capture"):
                       conflict==CaptureOther?tr("Conflict: another module is using capture"):tr("Module off");
            starting=false;
        } else if(armTicksToNs(armGetSystemTick()-connectingSince)>3000000000ULL) {
            diagnosticError=true;
            diagnostic=tr("Module unresponsive or outdated");
            starting=false;
        } else diagnostic=tr("Connecting…");
    }
    void updateRuntime() {
        updateStatus.clear();
        updateError=false;
        if(!previous && !restartAfterExit) return;
        const auto legacy=omnirec::update::version(liveVersion.c_str());
        // 0.9.63 omitted enabled from snapshots. Its shutdown still sets
        // "Module off" under the same lock, before draining sessions.
        if(previous && online && !restartAfterExit && liveVersion=="0.9.63" &&
           (info.active || (info.status[0] && std::strncmp(info.status,"Module off",sizeof info.status)!=0)))
            info.enabled=1;
        if(previous && legacy<omnirec::update::version("0.9.65")) {
            updateStatus=tr("Restart Switch to replace the old launcher");
            updateError=true;
            return;
        }
        const auto now=clockMs();
        if(previous && online && info.enabled && (info.busy || info.active || requestPending || saveStart)) {
            // Keep stop/save usable. Retry only after the old writer is idle.
            return;
        }
        if(!restartAfterExit && !(previous && online && info.enabled)) return;
        if(!restartAfterExit) {
            if(now>=nextPackageCheck) {
                packagesReady=omnirec::update::installed();
                nextPackageCheck=now+2000;
            }
            if(!packagesReady || attemptedRestart) {
                updateStatus=tr("Check update files");
                updateError=true;
                return;
            }
            u64 app=0;
            const Result rc=pmdmntGetApplicationProcessId(&app);
            if(R_VALUE(rc)!=MAKERESULT(15,1)) {
                updateStatus=tr(R_SUCCEEDED(rc)?"Close game to update":"Cannot read status");
                updateError=R_FAILED(rc);
                return;
            }
            switchBackground(false,true);
            if(!restartAfterExit) return;
        }
        updateStatus=online && info.connections?
            formatLabel("Module off · Open connections: {n}",std::to_string(info.connections)):
            tr("Updating module…");
        // Keep polling while the old process forwards outstanding sessions.
        // Never force termination or launch B into a still-registered core.
        if(!absent || !coreAbsent() || !processAbsent(Launcher)) return;
        restartAfterExit=false;
        if(conflict!=CaptureFree) { updateStatus.clear(); return; }
        if(!omnirec::update::installed()) {
            notice(tr("Check update files"));
            return;
        }
        attemptedRestart=true;
        liveVersion.clear();
        moduleName=moduleLabel();
        connectingSince=0;
        switchBackground(true);
    }
    static u64 clockMs() { return uiTime(); }
    void syncTimer() {
        timerRow->isLocked=starting || requestPending || saveStart || (!online && !absent);
        // Use the same pause-adjusted snapshot as the elapsed clock.
        const bool live=showSnapshot() && info.active==1 && info.height && !saveStart;
        timerRow->sync(info.stopSeconds,live,info.seconds);
    }
    void lockSaving() {
        timerRow->isLocked=true;
        action->isLocked=true;
        action->icon=RecordButton::Icon::None;
        action->setText(tr("Saving"));
        action->setValue("");
    }
    // X belongs to the home page. A still belongs to the focused record button.
    bool canPause() const {
        return online && info.enabled && info.active==1 && info.height &&
               !saveStart && !requestPending && (packet&15)!=10;
    }
    unsigned advancePause(u64 down,u64 held) {
        if(pauseShown!=showCount) { pauseShown=showCount; pauseGesture={}; }
        if(!pauseGesture.wasDown && !((held|down)&HidNpadButton_X)) return 0;
        const bool single=!((down|held)&ALL_KEYS_MASK&~u64(HidNpadButton_X));
        const bool available=single && canPause() && !action->touchHeld() && !action->isTouchHolding();
        return pauseGesture.update(ult::nowNs(),down&HidNpadButton_X,held&HidNpadButton_X,
                                   available,omnirec::paused(info));
    }
    int drawStatusHint(Renderer* r,int x,int baseline,int w,bool reviewing,bool paused) {
        const bool live=canPause();
        const auto kind=live?(paused?StatusHint::Resume:StatusHint::Pause):
            reviewing?StatusHint::Current:
            !info.active && !requestPending && !starting && last.hint()?StatusHint::Last:StatusHint::None;
        if(kind==StatusHint::None) return 0;
        if(hintWidth!=w || shownHint!=kind) {
            hintWidth=w;
            shownHint=kind;
            const std::string hint=live?tr(paused?"Hold  to resume":"Hold  to pause"):
                std::string(" ")+tr(reviewing?"Current status":"Last recording");
            statusHint=layout::fit(r,hint,w*55/100,17,13);
        }
        const int left=x+w-16-statusHint.width;
        const auto amber=tsl::Color(menuCard::PauseAmber);
        paintLine(r,statusHint,left,baseline,Renderer::a(paused?amber:tsl::style::color::ColorHighlight));
        if(live && pauseShown==showCount && pauseGesture.hold.command) {
            const int fill=int(statusHint.width*pauseGesture.hold.fill);
            if(fill>0) r->drawRect(left,baseline+5,fill,3,Renderer::a(amber));
        }
        return statusHint.width+14;
    }
    bool drawAnimation(Renderer *r,int cx,int cy,bool banner) {
        const auto panel=banner?menuCard::Panel::HomeWithStatus:menuCard::Panel::Home;
        if(!saveStart) return drawCountdown(r,cx,cy,panel);
        drawSave(r,cx,cy,panel,info.seconds,info.countdownAlpha);
        return true;
    }
    void draw(Renderer *r,s32 x,s32 y,s32 w) {
        using namespace tsl::style::color;
        const bool banner=messageError && !message.empty() && armGetSystemTick()<noticeUntil;
        const bool animating=drawAnimation(r,x+w/2,y+menuCard::HomeHeight/2,banner);
        const int statusY=animating?21:25;
        if(animating) timerIcon={};
        const bool display=showSnapshot();
        const bool recording=display && info.active==1 && !saveStart;
        const bool reviewing=last.viewing() && !info.active && !requestPending && !animating;
        const bool paused=recording && omnirec::paused(info);
        const auto amber=tsl::Color(menuCard::PauseAmber);
        auto paint=[&](const layout::Line& f,int left,int baseline,tsl::Color ink) {
            paintLine(r,f,x+left,y+baseline,Renderer::a(ink));
        };
        if(animating && !banner) return;
        const int statusRoom=w-32-(animating?0:drawStatusHint(r,x,y+statusY,w,reviewing,paused));
        std::string off=tr("Module off");
        if(online && !info.enabled) {
            off=info.connections?formatLabel("Module off · Open connections: {n}",std::to_string(info.connections))
                                :tr("Module off · Releasing resources");
        }
        const bool occupied=absent && conflict!=CaptureFree;
        const bool reporting=!occupied && !message.empty();
        const bool updating=!occupied && !reporting && !updateStatus.empty();
        const auto now=clockMs();
        const bool idle=display && info.enabled && !info.active;
        const bool failed=!strcmp(info.status,"SD error or low space") ||
            !strcmp(info.status,"Write failed") || !strcmp(info.status,"Stream or write error") ||
            !strcmp(info.status,"Saved · Rename failed") || !strcmp(info.status,"Save failed") ||
            !strcmp(info.status,"No frames");
        if(!idle || !failed) idleError.clear();
        else if(idleError!=info.status) {
            idleError=info.status;
            idleErrorUntil=now+3500;
        }
        const bool warn=failed && (!idle || now<idleErrorUntil);
        const bool showLast=reviewing && !updating && !occupied && !reporting;
        const char* status=updating?updateStatus.c_str():occupied?diagnostic.c_str():reporting?message.c_str():
            showLast?tr("Last recording"):idle && !warn?tr("Ready"):
            display?(info.enabled?recorderStatus(info.status):off.c_str()):diagnostic.c_str();
        const bool fault=updating?updateError:occupied || (reporting?messageError:showLast?false:!display?diagnosticError:
            info.enabled && (warn || (info.active==1 && !info.fps10 && (
                !strcmp(info.status,"Cannot attach to process") || !strcmp(info.status,"Frame buffer not found") ||
                !strcmp(info.status,"Game excluded") || !strcmp(info.status,"Unsupported firmware") ||
                !strcmp(info.status,"Video engine stalled") || !strcmp(info.status,"Capture setup failed") ||
                !strcmp(info.status,"Source exceeds 1080p") || !strcmp(info.status,"Capture disabled")))));
        if(previousStatus!=status) { previousStatus=status; statusSince=now; }
        const auto since=occupied?std::max(shakeStart,statusSince):statusSince;
        const int dx=fault?shake(now-since):0;
        const auto statusLine=layout::fit(r,status,statusRoom,19,15);
        if(idle && warn && fault && !reporting && statusLine.overflow)
            idleErrorUntil=std::max<u64>(idleErrorUntil,since+1900+layout::scrollMs(statusLine.overflow));
        if(reporting && noticeUntil && statusLine.overflow) {
            const u64 readUntil=since+1900+layout::scrollMs(statusLine.overflow);
            if(readUntil>now)
                noticeUntil=std::max<u64>(noticeUntil,armNsToTicks(readUntil*1000000ULL));
        }
        paintLine(r,statusLine,x+16+dx,y+statusY,
                  Renderer::a(fault?errorInk():paused?amber:
                              recording?ColorHighlight:ColorText),since);
        if(animating) return;
        const bool live=recording && info.height;
        const int inset=live?34:0;
        const auto clock=recording?duration(info.seconds):
            reviewing?(last.ready()?last.length:"--:--:--"):std::string("00:00:00");
        const auto right=recording?sizeText(info.total):
            reviewing?(last.ready()?last.size:tr("Reading…")):std::string{};
        const auto headline=layout::row(r,clock,right,w-32-inset,44,19);
        const int phase=timerIcon.phase(live?(paused?3:1):0,showCount,now);
        constexpr int clockBaseline=72;
        if(live) timerIcon.draw(r,x+28,y+clockBaseline-headline.left.font*3/8,phase);
        paint(headline.left,16+inset,clockBaseline,paused?amber:ColorText);
        paint(headline.right,w-16-headline.right.width,clockBaseline-2,ColorDescription);
        auto metric=[&](int row,const char *name,const std::string &value) {
            const int top=menuCard::HomeHeight-16-(2-row)*26;
            const auto line=layout::row(r,name,value,w-32,18,19);
            paint(line.left,16,top,ColorDescription);
            paint(line.right,w-16-line.right.width,top,ColorText);
        };
        if(reviewing) {
            metric(0,tr("Video format"),last.ready()?last.video:"—");
            metric(1,tr("Media format"),last.ready()?last.format:"—");
            metric(2,tr("Recorded"),last.ready()?last.range:"—");
            return;
        }
        char profile[64]={};
        if(display) {
            if(paused) snprintf(profile,sizeof profile,"%up · — FPS",info.height?info.height:omnirec::resolution(info.config));
            else if(info.height) snprintf(profile,sizeof profile,"%up · %u.%u FPS",info.height,info.fps10/10,info.fps10%10);
            else snprintf(profile,sizeof profile,"%up · %u FPS · %s",omnirec::resolution(info.config),omnirec::fps(info.config),tr(qualities[info.config&3]));
        }
        metric(0,recording?tr("Live video"):tr("Video format"),display?profile:"—");
        std::string format="—",space="—";
        if(display) {
            format=(info.videoFlags&1)?"MP4":"MKV";
            format+=" · ";
            format+=(info.config&8)?tr("No audio"):"PCM";
            space=sizeText(info.freeBytes);
            if(recording) {
                const auto estimate=omnirec::remaining(info);
                space+=" · ";
                space+=estimate?duration(estimate):tr("Estimating…");
            }
        }
        metric(1,tr("Media format"),format);
        metric(2,tr("Free space"),space);
    }
public:
    tsl::elm::Element *createUI() override {
        auto frame=new RecorderFrame(this);
        frame->setHeader(new tsl::elm::CustomDrawer(drawBrand));
        auto list=new List();
        list->addItem(new tsl::elm::CustomDrawer([this](Renderer *r,s32 x,s32 y,s32 w,s32){draw(r,x,y,w);}),menuCard::HomeHeight);
        action=new RecordButton();
        recordTitle=new RecordingHeading(this,action);
        list->addItem(recordTitle);
        action->setClickListener([this](u64 b) {
            if(!(b&HidNpadButton_A)) return false;
            if(!online || !info.enabled || saveStart || requestPending) return true;
            noticeUntil=0;
            const u32 command=info.active==2?4:info.active?2:1;
            const auto source=FeedbackAvailability::inputSlot(HidNpadButton_A,action->touchHeld());
            const u32 routedCommand=command|(source<<8);
            const bool ok=R_SUCCEEDED(serviceDispatchIn(&server,28,routedCommand));
            requestPending=ok && command==1;
            if(requestPending) {
                last.reset();
                recordTitle->sync(info,false);
                timerRow->isLocked=true;
            }
            if(ok) {
                message=tr("Request sent");
                messageError=false;
                if(requestPending) requestUntil=noticeUntil=armGetSystemTick()+armNsToTicks(750000000);
            } else notice(tr("Module connection failed"));
            if(ok && command==2) {
                saveStart=clockMs();
                packetTick=packet=confirmed=0;
                lockSaving();
            }
            if(ok && command==4) {
                packetTick=0;
                menuHeartbeat(true);
                requestPending=false;
                message.clear();
            }
            next=0;
            return true;
        });
        list->addItem(action);
        timerRow=new StopTimerRow();
        timerRow->setClickListener([this](u64 b) {
            if(!(b&HidNpadButton_A)) return false;
            if(!refreshForInput()) return true;
            if(starting || (!online && !coreAbsent())) {
                notice(starting?tr("Starting module…"):tr("Cannot read status"));
                return true;
            }
            omnirec::ini::Config cfg{};
            if(!omnirec::ini::inspect<omnirec::ini::OverlayFile>(cfg)) {
                notice(tr("Cannot read settings"));
                return true;
            }
            tsl::changeTo<TimerPage>(cfg.timerPicks,online?info.stopSeconds:cfg.recording.stopSeconds,[this](unsigned seconds) {
                info.stopSeconds=seconds;
                syncTimer();
                next=0;
            });
            return true;
        });
        list->addItem(timerRow);
        module=new AutoRow<AutoStartToggleListItem>(tr("sys-module"),std::string("")+tr("Off"));
        auto *controlsTitle=new ControlsHeading(this,module);
        list->addItem(controlsTitle);
        options=new AutoRow<Item>(tr("Settings"),ult::DROPDOWN_SYMBOL);
        options->setClickListener([this](u64 b) {
            if(!(b&HidNpadButton_A)) return false;
            if(!refreshForInput()) return true;
            // Browsing is safe while recording. The recorder validates each
            // write against its current state, including starts from a shortcut.
            if(online) {
                tsl::changeTo<Settings>(info.config,info.countdownAlpha,bool(info.videoFlags&1),info.captureStatus,info.gapStep,u8((info.videoFlags>>1)&omnirec::AllLayers));
            } else if(!starting && coreAbsent()) {
                omnirec::ini::Config cfg{};
                if(!omnirec::ini::inspect<omnirec::ini::OverlayFile>(cfg)) {
                    notice(tr("Cannot read settings"));
                } else {
                    const u32 raw=cfg.recording.config;
                    tsl::changeTo<Settings>(raw,cfg.recording.countdownAlpha,cfg.recording.mp4,0,cfg.recording.gapStep,cfg.recording.layers);
                }
            } else notice(starting?tr("Starting module…"):tr("Cannot read status"));
            return true;
        });
        list->addItem(options);
        module->isLocked=true;
        module->setClickListener([this,controlsTitle](u64 b) {
            if(b&HidNpadButton_A) {
                if(!refreshForInput()) {
                    controlsTitle->denied();
                    return true;
                }
                refreshModule();
                if(module->isLocked) {
                    controlsTitle->denied();
                    if(absent && conflict!=CaptureFree) shakeStart=clockMs();
                    else module->shakeHighlight(tsl::FocusDirection::Right,true);
                } else switchBackground(!(online && info.enabled));
                return true;
            }
            if(b&HidNpadButton_Y) {
                const auto state=omnirec::bootState();
                const bool enable=state==omnirec::BootState::Off;
                u32 rc=0;
                if(state==omnirec::BootState::Error ||
                   !sendSettings(enable?omnirec::ini::BootOn:omnirec::ini::BootOff,rc) || rc) {
                    notice(rc==1?tr("Stop recording first"):tr("Cannot update auto-start"));
                } else {
                    triggerSettingsFeedback();
                    notice(enable?tr("Auto-start on"):tr("Auto-start off"),false);
                }
                refreshModule();
                return true;
            }
            return false;
        });
        list->addItem(module);
        frame->setContent(list);
        // Populate both the header and the list before their first draw.
        update();
        return frame;
    }
    ~Menu() override {
        if(launchWorker.joinable()) launchWorker.join();
    }
    bool handleInput(u64 down,u64 held,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const bool focused=getFocusedElement()==action;
        // Leaving the local preview never depends on a recorder IPC call.
        // Refresh only on entry in case an external shortcut started recording.
        if((down&HidNpadButton_X) && !((down|held)&ALL_KEYS_MASK&~u64(HidNpadButton_X)) &&
           !info.active && !requestPending && !saveStart && (packet&15)!=10) {
            if(last.viewing()) {
                last.toggle();
                return true;
            }
            if(!starting && refreshForInput() && !info.active && !saveStart && last.toggle()) {
                noticeUntil=0;
                message.clear();
            }
            return true;
        }
        const u32 pauseAction=advancePause(down,held);
        if(pauseAction) {
            const auto source=FeedbackAvailability::inputSlot(HidNpadButton_X);
            // A shortcut may have changed state during the hold. Verify only on
            // completion, never poll the recorder per frame while X is held.
            if(refreshForInput() && canPause() &&
               omnirec::paused(info)==(pauseAction==omnirec::ResumeRecording)) {
                const u32 routedCommand=pauseAction|(source<<8);
                if(R_FAILED(serviceDispatchIn(&server,28,routedCommand))) notice(tr("Module connection failed"));
                else {
                    noticeUntil=0;
                    next=armGetSystemTick()+armNsToTicks(120000000);
                }
            }
            return true;
        }
        const bool firstTouch=action->isTouchHolding() && !action->touchHeld();
        bool accepted=true;
        if(focused && ((down&KEY_A) || firstTouch)) {
            const auto displayed=info.active;
            const bool finishing=saveStart!=0;
            accepted=refreshForInput() && (finishing || displayed==info.active);
            action->isLocked=!accepted || !(online && info.enabled);
        }
        // Advance even on rejection so a held touch cannot become a fresh press.
        const unsigned command=accepted && online && info.enabled && !saveStart && !requestPending
                              ? (info.active==2?4:info.active?2:1) : 0;
        if(action->advance(down,held,focused,command) || !accepted || pauseGesture.hold.command) return true;
        const bool tapped=ult::simulatedNextPage.exchange(false);
        if(!tapped && (!(down&KEY_RIGHT) || (held&~u64(KEY_RIGHT)&ALL_KEYS_MASK))) return false;
        if(!refreshForInput()) return true;
        if(online && info.active==2) {
            notice(tr("Wait for recording and saving to finish"));
            return true;
        }
        last.reset(); // History may delete or recover a recording.
        tsl::changeTo<History>();
        return true;
    }
    void update() override {
        const bool wasSaving=saveStart!=0,wasPaused=(packet&15)==3;
        menuHeartbeat(info.active!=0);
        if(saveStart) {
            last.reset();
            syncTimer();
            if(!confirmed) lockSaving();
            else {
                if((packet&15)>=7) action->setTextColor(errorInk());
                action->icon=RecordButton::Icon::None;
                action->setText((packet&15)==6?tr("Saved"):(packet&15)==8?tr("No frames"):tr("Save failed"));
            }
            return;
        }
        if(wasSaving || wasPaused!=((packet&15)==3)) next=0;
        if(seen!=showCount) {
            last.reset();
            readOfflineTimer=false;
        }
        // Do no history I/O while recording. Yield between chunks even on
        // very large cards, independently of the slower status refresh.
        if(seen==showCount && !starting && !info.active && !requestPending &&
           !wasSaving && (packet&15)!=10 && (online || absent)) {
            if(const auto error=last.update()) notice(error);
        }
        if(online && info.active==2) {
            if((packet&15)>=11) return;
            next=0;
        }
        if(launchWorker.joinable()) {
            const int result=launchResult.exchange(0);
            if(!result) return;
            launchWorker.join();
            if(result<0) {
                starting=false;
                absent=!online && !running(Core) && !running(Launcher);
                notice(tr("Start failed. Check installation"));
            }
            // A warm launch only starts B. The authenticated session to A
            // still holds the settings, elapsed time and free-space snapshot.
            if(!online || !verified) connectingSince=0;
            next=0;
        }
        if(seen==showCount && armGetSystemTick()<next) return;
        next=armGetSystemTick()+armNsToTicks(500000000);
        if(armGetSystemTick()>=noticeUntil) message.clear();
        checkVersion();
        omnirec::Info fresh{};
        online=(verified || previous) && query(fresh);
        if(online) {
            if(fresh.active || info.active || info.total!=fresh.total || wasSaving) last.reset();
            info=fresh;
            haveSnapshot=true;
            if(info.enabled || !running(Launcher)) starting=false;
        }
        settleRequest();
        if(requestPending) next=armGetSystemTick()+armNsToTicks(25000000);
        else if(starting) next=armGetSystemTick()+armNsToTicks(100000000);
        if(online && info.active==2) {
            packetTick=0;
            menuHeartbeat(true);
        }
        if((verified || previous) && !online) {
            absent=coreAbsent() && processAbsent(Launcher);
            diagnosticError=!starting && !absent && info.enabled;
            diagnostic=starting?tr("Starting module…"):(absent || !info.enabled)?tr("Module off"):tr("Cannot read status");
            verified=previous=false;
            connectingSince=0;
            next=armGetSystemTick()+armNsToTicks(100000000);
        }
        updateRuntime();
        if(!online && absent && !readOfflineTimer) {
            readOfflineTimer=true;
            omnirec::ini::Config cfg{};
            if(omnirec::ini::readConfig<omnirec::ini::OverlayFile>(cfg))
                info.stopSeconds=cfg.recording.stopSeconds;
        }
        if(restartAfterExit) next=armGetSystemTick()+armNsToTicks(150000000);
        const bool enabled=online && info.enabled;
        refreshModule();
        const unsigned seconds=omnirec::countdown(info.config);
        const std::string start=seconds?tr("Start recording"):tr("Record now");
        recordTitle->sync(info,enabled && !requestPending);
        syncTimer();
        action->isLocked=!enabled;
        options->isLocked=starting || (!online && !absent);
        action->clearTextColor();
        action->icon=!enabled || !info.active?RecordButton::Icon::Start:
                     info.active==2?RecordButton::Icon::Cancel:RecordButton::Icon::Stop;
        action->setText(!enabled?tr("Start recording"):online&&info.active==2?tr("Cancel countdown"):online&&info.active?tr("Stop and save"):start);
        const bool disabled=!starting && (absent || (online && !info.enabled));
        action->setValue(enabled && info.active==2?"":enabled?recordingShortcut(info.config,info.captureStatus):
                         disabled?tr("Enable module"):starting?tr("Starting"):"",!disabled);
        if(disabled) action->setValueColor(tsl::Color(15,3,4,15));
        else action->clearValueColor();
    }
};
class Recorder : public tsl::Overlay {
    void initServices() override {
        // SM is already open here, before Ultrahand initializes vi:m.
        const auto name=smEncodeName("omrec");
        u8 present=0;
        if(R_SUCCEEDED(tipcDispatchInOut(smGetServiceSessionTipc(),65100,name,present)) &&
           (present&1) && R_SUCCEEDED(smGetService(&server,"omrec"))) {
            const u32 opening=1;
            serviceDispatchIn(&server,32,opening);
        }
    }
    void onShow() override { ++showCount; }
    void onHide() override { stopPreview(); }

    void exitServices() override {
        stopPreview();
        // libultrahand calls this after exitScreen() has destroyed its layer.
        if(serviceIsActive(&server)) {
            const u32 released=3;
            serviceDispatchIn(&server,28,released);
        }
        serviceClose(&server);
    }
    std::unique_ptr<tsl::Gui> loadInitialGui() override {
        if(serviceIsActive(&server)) {
            const u32 opening=0;
            serviceDispatchIn(&server,32,opening);
        }
        initializeLocale();
        return initially<Menu>();
    }
};
}
int main(int argc,char **argv) { return tsl::loop<Recorder>(argc,argv); }
