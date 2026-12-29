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
#include "media_details.hpp"
#include "overlay_config.hpp"
#include "feedback_hid.hpp"
#include "timestamps.hpp"
#include <cmath>
#include <thread>
#include <cJSON.h>
#include "autostart.hpp"
#include "module_item.hpp"
#include "icon.hpp"
#include "menu_card.hpp"
#include "record_hold.hpp"
#include "layout.hpp"

namespace {
using Item=tsl::elm::ListItem;
using Renderer=tsl::gfx::Renderer;
#include "controls.hpp"
static Service server{};
// All pages share one save timeline, including when B returns to the home page.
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
    if(packetTick && now-packetTick<((packet&15)==10 || (packet&15)==2?15u:(fast || saveStart)?25u:120u)) return;
    packetTick=now;
    sendMenuPixels=false;
    if(R_FAILED(serviceDispatchOut(&server,31,packet))) {
        saveStart=confirmed=packet=0;
        return;
    }
    const auto scene=packet&15;
    const bool saving=scene>=5 && scene<=8;
    sendMenuPixels=(scene==0 || scene==1 || scene==2 || scene==4) && (packet&0x80000000u);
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
static void drawSave(Renderer *r,int cx,int cy,bool compact,unsigned fallbackSeconds,unsigned alpha) {
    const auto now=uiTime();
    const auto scene=packet&15;
    const bool saving=scene>=5 && scene<=8;
    menuCard::draw(r,cx,cy,confirmed?scene:5,saving?(packet>>11)&0xfffff:fallbackSeconds,
                   int(now-saveStart),confirmed?int(now-confirmed):0,saving?(packet>>4)&127:alpha,compact);
}
static void drawPageSave(Renderer *r) {
    if(!saveStart && (packet&15)!=10) return;
    const int x=tsl::cfg::FramebufferWidth/2,y=tsl::cfg::FramebufferHeight/2;
    if((packet&15)==10) {
        menuCard::draw(r,x,y,10,packet>>11,0,0,(packet>>4)&127);
        return;
    }
    r->drawRoundedRect(x-138,y-104,276,208,22,Renderer::a(tsl::Color(1,1,1,14)));
    drawSave(r,x,y,false,0,0);
}
#include "locale.hpp"
static unsigned showCount;
static std::string glyph(unsigned n) {
    std::string label=n==0?tr("Off"):n==omnirec::Capture?tr("Capture button"):omnirec::ini::keys[n];
    ult::convertComboToUnicode(label);
    return label;
}
static std::string shortcutHoldLabel(unsigned step) {
    constexpr const char *seconds[]={"","0.5","1","1.5","2","2.5","3"};
    if(!step || step>=std::size(seconds)) return tr("Off");
    return formatLabel("{n} s",seconds[step]);
}
static std::string recordingShortcut(u32 config) {
    const auto mode=omnirec::shortcutMode(config);
    if(!mode) return tr("No shortcut");
    std::string keys=mode==omnirec::Capture?tr("Capture"):glyph(mode);
    return keys+" · "+shortcutHoldLabel(omnirec::holdStep(config));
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
static void drawLogo(Renderer *r,s32 left,s32 top) {
    for(unsigned y=0;y<52;++y) for(unsigned x=0;x<52;++x) {
        tsl::Color c(Icon[y][x]);
        if(c.a) r->setPixelBlendDst(left+20+x,top+21+y,Renderer::a(c));
    }
    const auto ink=Renderer::a(tsl::defaultTextColor);
    const int dx=r->drawString("Omni",false,left+84,top+48,32,ink).first;
    r->drawString("Rec",false,left+84+dx,top+48,32,Renderer::a(tsl::Color(15,3,4,15)));
    r->drawString(std::string("v" APP_VERSION "  ·  ")+authorName,false,left+85,top+72,15,Renderer::a(tsl::bannerVersionTextColor));
}

static void setPageHeader(tsl::elm::HeaderOverlayFrame *frame,std::string title,std::string detail={}) {
    frame->setHeader(new tsl::elm::CustomDrawer([title,detail](Renderer *r,s32 left,s32 top,s32 width,s32) {
        drawLogo(r,left,top);
        r->drawRect(left+235,top+15,1,66,r->aWithOpacity(tsl::topSeparatorColor));
        const auto line=[&](const std::string &text,int y,int font,tsl::Color ink) {
            const int room=width-267;
            auto f=layout::fit(r,text,room,font);
            paintLine(r,f,left+235+(width-235-f.width)/2,top+y,Renderer::a(ink),0,0,97);
        };
        line(title,detail.empty()?57:44,26,tsl::defaultTextColor);
        if(!detail.empty()) line(detail,72,15,tsl::bannerVersionTextColor);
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
    std::unique_ptr<u8[]> copy(new(std::nothrow) u8[bytes]);
    if(copy) {
        std::memcpy(copy.get(),src,bytes);
        if(R_SUCCEEDED(submit(copy.get()))) { stage=true; next=now+50; return; }
    }
    stage=false;
    next=now+500;
}
class Frame : public tsl::elm::HeaderOverlayFrame {
public:
    explicit Frame(const std::string& title,const std::string& detail={}):HeaderOverlayFrame(97) {
        setPageHeader(this,title,detail);
    }
    void draw(Renderer *r) override {
        menuHeartbeat();
        // Only home and history have a page switch in the footer.
        ult::hasNextPageButton.store(false);
        ult::nextPageWidth.store(0);
        ult::noClickableItems.store(false);
        HeaderOverlayFrame::draw(r);
        drawPageSave(r);
        submitMenu(r);
    }
};

// Switch FS paths are relative to the mounted SD filesystem.
static constexpr const char *recordDir=ROOT+sizeof("sdmc:")-1;
static std::string recordPath(const std::string& name) {
    return std::string(recordDir)+"/"+name;
}
static bool loadCatalog(hist::Catalog& out) {
    FsFileSystem *fs=fsdevGetDeviceFileSystem("sdmc");
    FsDir dir{};
    if(!fs || R_FAILED(fsFsOpenDirectory(fs,recordDir,FsDirOpenMode_ReadFiles,&dir))) return false;
    auto batch=std::make_unique<FsDirectoryEntry[]>(16);
    unsigned char header[1536];
    bool ok=true;
    for(;;) {
        s64 n=0;
        if(R_FAILED(fsDirRead(&dir,&n,16,batch.get()))) { ok=false; break; }
        if(!n) break;
        for(s64 i=0;i<n;i++) {
            const auto& item=batch[i];
            if(item.file_size<s64(omnirec::dates::Total) || !hist::safeName(item.name)) continue;
            const std::string path=recordPath(item.name);
            FsFile f{};
            if(R_FAILED(fsFsOpenFile(fs,path.c_str(),FsOpenMode_Read,&f))) { out.incomplete=true; continue; }
            u64 read=0;
            const auto result=fsFileRead(&f,0,header,sizeof header,FsReadOption_None,&read);
            fsFileClose(&f);
            if(R_SUCCEEDED(result) && read==std::min<u64>(item.file_size,sizeof header))
                out.add(item.name,item.file_size,header,read);
            else out.incomplete=true;
        }
    }
    fsDirClose(&dir);
    if(ok) out.finish();
    return ok;
}
#include "history_details.hpp"
static void drawPreviewRing(Renderer *r);
class RecorderFrame : public tsl::elm::HeaderOverlayFrame {
    tsl::Gui *owner;
    const bool history;
    bool showingBootHint=false,moduleLocked=false;
public:
    bool previewControls=false,previewEnabled=false;
    const bool* historyRightTime=nullptr;
    Item *module=nullptr;
    Heading *controlsTitle=nullptr;
    explicit RecorderFrame(tsl::Gui *gui,bool right=false):HeaderOverlayFrame(97),owner(gui),history(right){}
    void draw(Renderer *r) override {
        auto *focused=owner->getFocusedElement();
        const bool onModule=module && focused==module;
        const bool locked=focused && focused->isLockedFocus();
        if(controlsTitle && (showingBootHint!=onModule || (onModule && moduleLocked!=locked))) {
            showingBootHint=onModule;
            moduleLocked=locked;
            if(onModule) controlsTitle->setText(std::string(tr("Controls   Auto-start"))+ult::DIVIDER_SYMBOL+" "+tr(locked?"Locked":"Toggle"));
            else controlsTitle->setText(tr("Controls"));
        }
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
            r->drawStringWithColoredSections(key.text,false,previewControls && i==2?yButton:history?historyButtons:tsl::s_footerSpecialChars,
                keyX,693,key.font,dim?tsl::unfocusedColor:tsl::bottomTextColor,dim?tsl::unfocusedColor:tsl::buttonColor);
            if(key.overflow) r->disableScissoring();
            x+=key.width+gap;
        }
        if(m_header) m_header->frame(r);
        if(m_contentElement) m_contentElement->frame(r);
        if(history || previewControls) drawPageSave(r);
        if(previewControls && !saveStart && (packet&15)!=10) drawPreviewRing(r);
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
static bool readWriter(std::string& group,bool& busy) {
    group.clear();
    busy=false;
    if(coreAbsent()) return true;
    omnirec::Info info{};
    if(!query(info) && !(connectServer() && query(info))) return coreAbsent();
    if(info.active==1) {
        char hex[32];
        omnirec::dates::idHex(hex,info.recordingId);
        group.assign(hex,sizeof hex);
        if(group.find_first_not_of('0')==std::string::npos) return false;
    } else busy=info.active || info.busy;
    return true;
}
static const char* deletionBlock(const hist::Recording& entry) {
    std::string group;
    bool busy=false;
    if(!readWriter(group,busy)) return tr("Cannot read status");
    if(busy || entry.parts.empty()) return tr("Wait for recording and saving to finish");
    for(const auto& part:entry.parts)
        if(!group.empty() && part.group==group) return tr("Wait for recording and saving to finish");
    return nullptr;
}
#include "history_ui.hpp"

static bool sendSettings(u64 request,u32 &rc) {
    if(omnirec::effective(u32(request),tsl::cfg::launchCombo,entryKeys())!=u32(request)) {
        rc=4;
        return true;
    }
    if(serviceIsActive(&server)) {
        if(R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc))) return true;
        serviceClose(&server);
    }
    if(!coreAbsent()) return false;
    rc=0;
    return omnirec::ini::saveRecording(request);
}
class Shortcuts : public tsl::Gui {
    u32 &config;
    Item *selected=nullptr;
    Heading *hint=nullptr;
    List *list=nullptr;
    Item *captureRow=nullptr;
    Item *replayRow=nullptr;
    u8 &captureStatus, &gapStep;
    using GapBar=LocalBar<tsl::elm::NamedStepTrackBarV2>;
    GapBar *gapBar=nullptr;
    tsl::elm::CustomDrawer *gapNote=nullptr;
    std::vector<std::string> intervals;
    void syncGap(unsigned mode,int index) {
        if(!mode) {
            if(gapBar) {
                list->removeItem(gapBar);
                list->removeItem(gapNote);
                gapBar=nullptr;
                gapNote=nullptr;
            }
            return;
        }
        if(gapBar) return;
        if(intervals.empty()) {
            for(unsigned i=0;i<=omnirec::GapMaxStep;i++)
                intervals.push_back(std::to_string(omnirec::gapMs(i))+" ms");
        }
        gapBar=new GapBar(tr("Tap interval"),"",intervals,nullptr,nullptr,{},"",true,true);
        gapBar->setValueAndIndex(gapStep);
        gapBar->setSimpleCallback([this](s16 step,s16) {
            if(!gapBar || !gapBar->isFinalUpdate() || step==gapStep) return;
            u32 rc=0;
            if(!sendSettings(omnirec::tapGapRequest(config,step),rc) || rc) {
                gapBar->setValueAndIndex(gapStep);
                hint->error(rc==1?tr("Stop recording first"):tr("Could not save. Try again"));
                return;
            }
            gapStep=step;
            updateHint();
        });
        gapNote=new tsl::elm::CustomDrawer([since=uiTime()](Renderer *r,s32 x,s32 y,s32 w,s32){
            auto line=layout::fit(r,tr("Longer intervals delay screenshots"),int(w)-32,15,15);
            paintLine(r,line,x+16,y+18,Renderer::a(tsl::style::color::ColorDescription),since);
        });
        list->addItem(gapBar,0,index);
        list->addItem(gapNote,30,index<0?-1:index+1);
    }
    void updateHint() {
        hint->setText(tr("System button"));
        if(!captureRow || omnirec::modeOf(config)!=omnirec::Capture) {
            syncGap(0,-1);
            if(replayRow) list->removeItem(replayRow);
            replayRow=nullptr;
            return;
        }
        if(captureStatus&4) hint->error(tr("System action unavailable"));
        const unsigned mode=(captureStatus&3)%3;
        const char *names[]={"Disabled","Double tap","Triple tap"};
        if(replayRow) {
            replayRow->setValue(tr(names[mode]));
            const int index=list->getIndexInList(replayRow);
            syncGap(mode,index<0?-1:index+1);
            return;
        }
        replayRow=new AutoRow<SettingItem>(tr("Save replay with Capture"),tr(names[mode]));
        replayRow->setClickListener([this](u64 buttons) {
            if(!(buttons&HidNpadButton_A)) return false;
            const unsigned next=((captureStatus&3)+1)%3;
            u32 rc=0;
            if(!sendSettings(omnirec::replayRequest(config,next),rc) || rc) {
                hint->error(rc==5?tr("System action unavailable"):rc==1?tr("Stop recording first"):tr("Could not save. Try again"));
                return true;
            }
            captureStatus=next;
            updateHint();
            return true;
        });
        const int index=list->getIndexInList(captureRow);
        list->addItem(replayRow,0,index<0?-1:index+1);
        syncGap(mode,index<0?-1:index+2);
    }
    bool save(u32 raw) {
        u32 rc=0;
        if(!sendSettings(raw,rc) || rc) {
            hint->error(rc==1?tr("Stop recording first"):rc==4?tr("Shortcut already in use"):rc==5?tr("System action unavailable"):tr("Could not save. Try again"));
            return false;
        }
        config=raw;
        captureStatus&=3;
        updateHint();
        return true;
    }
public:
    Shortcuts(u32 &current,u8 &status,u8 &step):config(current),captureStatus(status),gapStep(step) {}
    tsl::elm::Element *createUI() override {
        auto frame=new Frame(tr("Record shortcut"));
        list=new List();
        list->addItem(new Heading(tr("Shortcut activation")));
        std::vector<std::string> steps;
        for(unsigned i=0;i<=6;++i) steps.push_back(shortcutHoldLabel(i));
        auto bar=new LocalBar<tsl::elm::NamedStepTrackBarV2>(tr("Hold time"),"",steps,
            nullptr,nullptr,{},"",true,true);
        bar->setValueAndIndex(omnirec::holdStep(config));
        bar->setSimpleCallback([this,bar](s16 step,s16) {
            if(!bar->isFinalUpdate()) return;
            const auto next=omnirec::withHoldStep(config,step);
            if(next!=config && !save(next)) bar->setValueAndIndex(omnirec::holdStep(config));
        });
        list->addItem(bar);
        hint=new Heading(tr("System button"));
        list->addItem(hint);
        const u32 blocked=reserved();
        auto add=[&](unsigned n) {
            if(blocked&(1u<<n)) return;
            auto item=new AutoRow<Item>(glyph(n));
            if(n==omnirec::Capture) captureRow=item;
            item->setRadioSelector();
            if(n==omnirec::modeOf(config)) {
                selected=item;
                item->setValue(ult::CHECKMARK_SYMBOL);
            }
            item->setClickListener([this,n,item](u64 b) {
                if(!(b&HidNpadButton_A)) return false;
                if(reserved()&(1u<<n)) { hint->error(tr("Shortcut already in use")); return true; }
                if(!save(omnirec::withMode(config,n))) return true;
                if(selected) selected->setValue("");
                selected=item;
                item->setValue(ult::CHECKMARK_SYMBOL);
                return true;
            });
            list->addItem(item);
        };
        add(omnirec::Capture);
        updateHint();
        list->addItem(new Heading(tr("Button combinations")));
        for(unsigned n:{1u,6u,7u,8u,2u,9u,10u,11u,12u,13u,4u}) add(n);
        for(unsigned n=14;n<=22;n++) add(n);
        add(3);
        for(unsigned n=23;n<omnirec::KeyCount;n++) add(n);
        frame->setContent(list);
        return frame;
    }
};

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
                    title->error(rc==1?tr("Stop recording first"):tr("Settings not saved"));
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
class IndicatorsMenu : public tsl::Gui {
    u32 &config,&countAlpha;
    Heading *notice;
    tsl::elm::TrackBarV2 *delay,*place;
    OpacityBar *alpha,*countBar;
    std::vector<std::string> slots{tr("Off"),tr("Top left"),tr("Top center"),tr("Top right"),tr("Bottom left"),tr("Bottom center"),tr("Bottom right")};
    std::vector<std::string> delaySteps{tr("Off"),formatLabel("{n} s","1"),formatLabel("{n} s","2"),formatLabel("{n} s","3"),formatLabel("{n} s","4"),formatLabel("{n} s","5")};
    FeedbackAvailability hardware;
    FeedbackItem *rows[fb::Count]{};
    void updateCountdownRow(unsigned seconds) {
        countBar->disabled=seconds==0;
        for(unsigned i=0;i<fb::Count;i++) {
            if(!rows[i]) continue;
            rows[i]->setCapabilities(hardware.caps);
            lockFeedback(rows[i],!hardware.caps || (i==fb::Countdown && !seconds) ||
                         (i==fb::Running && !(hardware.caps&fb::Controller::LightAvailable)));
        }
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
            notice->error(rc==1?tr("Stop recording first"):tr("Settings not saved"));
            return;
        }
        config=raw;
        countAlpha=nextCount;
        refresh();
    }
public:
    bool handleInput(u64 down,u64,const HidTouchState&,HidAnalogStickState,HidAnalogStickState) override {
        const bool touch=ult::stillTouching.load() && hardware.slot!=9;
        if((down || touch) && hardware.refreshDevices(down,touch)) updateCountdownRow(delay->getIndex());
        return false;
    }
    void update() override {
        if(hardware.refreshDevices()) updateCountdownRow(delay->getIndex());
    }
    IndicatorsMenu(u32 &value,u32 &percent):config(value),countAlpha(percent) {}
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
        if(omnirec::ini::load<omnirec::ini::OverlayFile>(cfg)) addFeedback(list,cfg,rows,[this](bool touch) {
            if(hardware.refreshDevices(HidNpadButton_A,touch)) updateCountdownRow(delay->getIndex());
        });
        hardware.refreshDevices(HidNpadButton_A,Item::getInputMode()!=tsl::InputMode::Controller,true);
        refresh();
        frame->setContent(list);
        return frame;
    }
};
class Settings : public tsl::Gui {
    Item *quality,*resolution,*rate,*sound,*combo,*naming,*format,*visibility;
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
        combo->setValue(glyph(omnirec::shortcutMode(config)));
        notice->setText(tr("Recording and saving"));
    }
    void save(u32 raw,u32 nextCount=101,bool toggleFormat=false) {
        if(nextCount==101) nextCount=countAlpha;
        u32 rc=0;
        if(!sendSettings(toggleFormat?omnirec::formatRequest(raw,!mp4):omnirec::updateRequest(raw,nextCount),rc) || rc) {
            refresh();
            notice->error(rc==1?tr("Stop recording first"):tr("Settings not saved"));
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
            auto item=new AutoRow<SettingItem>(title);
            item->setClickListener([this,id](u64 buttons) {
                if(!(buttons&HidNpadButton_A)) return false;
                if(id==0) save((config&~3u)|((config&3)+1)%3);
                if(id==1) save(config^4);
                if(id==2) save(config^8);
                if(id==3) tsl::changeTo<Shortcuts>(config,captureStatus,gapStep);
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
        combo=row(tr("Record shortcut"),3);
        naming=row(tr("File naming"),7);
        format=row(tr("File format"),8);
        row(tr("Visuals and haptics"),10)->setValue(ult::DROPDOWN_SYMBOL);
        omnirec::ini::Config cfg{};
        const bool loaded=omnirec::ini::load<omnirec::ini::OverlayFile>(cfg);
        auto debugTitle=new Heading(tr("Debug"));
        list->addItem(debugTitle);
        auto logging=new AutoRow<tsl::elm::ToggleListItem>(tr("Runtime log"),loaded && cfg.logging,tr("On"),tr("Off"));
        logging->setStateChangedListener([debugTitle,logging](bool on) {
            u32 rc=0;
            const u64 request=on?omnirec::ini::LogOn:omnirec::ini::LogOff;
            bool saved=false;
            if(serviceIsActive(&server)) {
                if(R_SUCCEEDED(serviceDispatchInOut(&server,21,request,rc))) saved=rc==0;
                else serviceClose(&server);
            }
            if(!serviceIsActive(&server) && coreAbsent())
                saved=omnirec::ini::change<omnirec::ini::OverlayFile>(nullptr,nullptr,&on);
            if(!saved) {
                logging->setState(!on);
                debugTitle->error(tr("Settings not saved"));
            } else debugTitle->setText(tr("Debug"));
        });
        list->addItem(logging);

        refresh();
        frame->setContent(list);
        return frame;
    }
};

static void drawBrand(Renderer *r,s32 left,s32 top,s32 width,s32) {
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

// The custom brand header needs the same page hit region as OverlayFrame.
class HomeHeading : public Heading {
public:
    explicit HomeHeading(const char *title):Heading(title){}
    void layout(u16,u16,u16,u16) override {
        setBoundaries(getX(),getY(),getWidth(),48);
    }
};
static bool running(u64 tid) {
    u64 pid=0;
    return R_SUCCEEDED(pmdmntGetProcessId(&pid,tid)) && pid;
}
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
    enum class Icon { None, Start, Stop };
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
        const int inset=icon==Icon::None?0:28;
        const int w=getWidth()-inset;
        if(w!=measuredWidth || labels.left.text!=m_text_clean || labels.right.text!=m_value) {
            measuredWidth=w;
            labels=layout::row(r,m_text_clean,m_value,w-38,23,20);
            m_maxWidth=0;
        }
        RecordRow::drawInset(r,inset);
        if(!inset) return;
        const int cx=getX()+19+9,cy=getY()+m_listItemHeight/2;
        const auto red=Renderer::a(isLocked?tsl::offTextColor:tsl::Color(15,3,4,15));
        if(icon==Icon::Start) r->drawUniformRoundedRect(cx-9,cy-9,18,18,red);
        else r->drawRoundedRect(cx-8,cy-8,16,16,2,red);
    }
};

class Menu : public tsl::Gui {
    RecordButton *action;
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
    void lockSaving() {
        action->isLocked=true;
        action->icon=RecordButton::Icon::None;
        action->setText(tr("Saving"));
        action->setValue("");
    }
    bool drawAnimation(Renderer *r,int cx,int cy,bool compact) {
        const auto scene=packet&15;
        if(saveStart) {
            drawSave(r,cx,cy,compact,info.seconds,info.countdownAlpha);
            return true;
        }
        if(scene==10) {
            menuCard::draw(r,cx,cy,scene,packet>>11,0,0,(packet>>4)&127,compact);
            return true;
        }
        if(info.active==2 && scene>=11 && scene<=15) {
            const auto data=((packet>>24)<<16)|((packet>>11)&8191);
            menuCard::draw(r,cx,cy,scene,data,0,0,info.countdownAlpha,compact);
            return true;
        }
        return false;
    }
    void draw(Renderer *r,s32 x,s32 y,s32 w) {
        using namespace tsl::style::color;
        const bool banner=messageError && !message.empty() && armGetSystemTick()<noticeUntil;
        const bool animating=drawAnimation(r,x+w/2,y+102,banner);
        if(animating && !banner) return;
        const bool display=showSnapshot();
        const bool recording=display && info.active==1;
        auto paint=[&](const layout::Line& f,int left,int baseline,tsl::Color ink) {
            paintLine(r,f,x+left,y+baseline,Renderer::a(ink));
        };
        std::string off=tr("Module off");
        if(online && !info.enabled) {
            off=info.connections?formatLabel("Module off · Open connections: {n}",std::to_string(info.connections))
                                :tr("Module off · Releasing resources");
        }
        const bool occupied=absent && conflict!=CaptureFree;
        const bool reporting=!occupied && !message.empty();
        const bool updating=!occupied && !reporting && !updateStatus.empty();
        const char* status=updating?updateStatus.c_str():occupied?diagnostic.c_str():reporting?message.c_str():
            display?(info.enabled?tr(info.status):off.c_str()):diagnostic.c_str();
        const bool fault=updating?updateError:occupied || (reporting?messageError:!display?diagnosticError:
            info.enabled && (!strcmp(info.status,"SD error or low space") ||
            !strcmp(info.status,"Write failed") || !strcmp(info.status,"Stream or write error") ||
            !strcmp(info.status,"Saved · Rename failed") || !strcmp(info.status,"Save failed") ||
            !strcmp(info.status,"No frames") ||
            (info.active==1 && !info.fps10 && (
                !strcmp(info.status,"Cannot attach to process") || !strcmp(info.status,"Frame buffer not found") ||
                !strcmp(info.status,"Game excluded") || !strcmp(info.status,"Unsupported firmware") ||
                !strcmp(info.status,"Video engine stalled") || !strcmp(info.status,"Capture setup failed") ||
                !strcmp(info.status,"Source exceeds 1080p") || !strcmp(info.status,"Capture disabled")))));
        const auto now=clockMs();
        if(previousStatus!=status) { previousStatus=status; statusSince=now; }
        const auto since=occupied?std::max(shakeStart,statusSince):statusSince;
        const int dx=fault?shake(now-since):0;
        const auto statusLine=layout::fit(r,status,w-32,19,17);
        if(reporting && noticeUntil && statusLine.overflow) {
            const u64 readUntil=since+1900+layout::scrollMs(statusLine.overflow);
            if(readUntil>now)
                noticeUntil=std::max<u64>(noticeUntil,armNsToTicks(readUntil*1000000ULL));
        }
        paintLine(r,statusLine,x+16+dx,y+29,
                  Renderer::a(fault?errorInk():recording?ColorHighlight:ColorText),since);
        if(animating) return;
        const auto headline=layout::row(r,duration(display?info.seconds:0),display?sizeText(info.total):"",w-32,44,19);
        paint(headline.left,16,83,ColorText);
        paint(headline.right,w-16-headline.right.width,80,ColorDescription);
        auto metric=[&](int top,const char *name,const std::string &value) {
            const auto line=layout::row(r,name,value,w-32,18,19);
            paint(line.left,16,top,ColorDescription);
            paint(line.right,w-16-line.right.width,top,ColorText);
        };
        char profile[64]={};
        if(display) {
            if(info.height) snprintf(profile,sizeof profile,"%up · %u.%u FPS",info.height,info.fps10/10,info.fps10%10);
            else snprintf(profile,sizeof profile,"%up · %u FPS · %s",omnirec::resolution(info.config),omnirec::fps(info.config),tr(qualities[info.config&3]));
        }
        metric(121,recording?tr("Live video"):tr("Video format"),display?profile:"—");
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
        metric(153,tr("Media format"),format);
        metric(185,tr("Free space"),space);
    }
public:
    tsl::elm::Element *createUI() override {
        auto frame=new RecorderFrame(this);
        frame->setHeader(new tsl::elm::CustomDrawer(drawBrand));
        auto list=new tsl::elm::List();
        list->addItem(new tsl::elm::CustomDrawer([this](Renderer *r,s32 x,s32 y,s32 w,s32){draw(r,x,y,w);}),205);
        list->addItem(new HomeHeading(tr("Recording  Hold ")));
        action=new RecordButton();
        action->setClickListener([this](u64 b) {
            if(!(b&HidNpadButton_A)) return false;
            if(!online || !info.enabled || saveStart || requestPending) return true;
            noticeUntil=0;
            const u32 command=info.active==2?4:info.active?2:1;
            const auto source=FeedbackAvailability::inputSlot(HidNpadButton_A,action->touchHeld());
            const u32 routedCommand=command|(source<<8);
            const bool ok=R_SUCCEEDED(serviceDispatchIn(&server,28,routedCommand));
            requestPending=ok && command==1;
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
        frame->controlsTitle=new HomeHeading(tr("Controls"));
        list->addItem(frame->controlsTitle);
        options=new AutoRow<Item>(tr("Settings"),ult::DROPDOWN_SYMBOL);
        options->setClickListener([this](u64 b) {
            if(!(b&HidNpadButton_A)) return false;
            if(!refreshForInput()) return true;
            if(online && info.active) {
                notice(tr("Wait for recording and saving to finish"));
            } else if(online) {
                tsl::changeTo<Settings>(info.config,info.countdownAlpha,bool(info.videoFlags&1),info.captureStatus,info.gapStep,u8(info.videoFlags>>1));
            } else if(!starting && coreAbsent()) {
                omnirec::ini::Config cfg{};
                if(!omnirec::ini::load<omnirec::ini::OverlayFile>(cfg)) {
                    notice(tr("Cannot read settings"));
                } else {
                    const u32 raw=omnirec::effective(cfg.recording.config,tsl::cfg::launchCombo,entryKeys());
                    tsl::changeTo<Settings>(raw,cfg.recording.countdownAlpha,cfg.recording.mp4,cfg.recording.replay,cfg.recording.gapStep,cfg.recording.layers);
                }
            } else notice(starting?tr("Starting module…"):tr("Cannot read status"));
            return true;
        });
        list->addItem(options);
        module=new AutoRow<AutoStartToggleListItem>(tr("sys-module"),std::string("")+tr("Off"));
        frame->module=module;
        module->isLocked=true;
        module->setClickListener([this](u64 b) {
            if(b&HidNpadButton_A) {
                if(!refreshForInput()) return true;
                refreshModule();
                if(absent && conflict!=CaptureFree) shakeStart=clockMs();
                else if(module->isLocked) module->shakeHighlight(tsl::FocusDirection::Right,true);
                else switchBackground(!(online && info.enabled));
                return true;
            }
            if(b&HidNpadButton_Y) {
                const auto state=omnirec::flipBoot();
                if(state==omnirec::BootState::Error) notice(tr("Cannot update auto-start"));
                else {
                    triggerSettingsFeedback();
                    notice(state==omnirec::BootState::On?tr("Auto-start on"):tr("Auto-start off"),false);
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
        if(action->advance(down,held,focused,command) || !accepted) return true;
        const bool tapped=ult::simulatedNextPage.exchange(false);
        if(!tapped && (!(down&KEY_RIGHT) || (held&~u64(KEY_RIGHT)&ALL_KEYS_MASK))) return false;
        if(!refreshForInput()) return true;
        if(online && info.active==2) {
            notice(tr("Wait for recording and saving to finish"));
            return true;
        }
        tsl::changeTo<History>();
        return true;
    }
    void update() override {
        const bool wasSaving=saveStart!=0;
        menuHeartbeat(info.active!=0);
        if(saveStart) {
            if(!confirmed) lockSaving();
            else {
                if((packet&15)>=7) action->setTextColor(errorInk());
                action->icon=RecordButton::Icon::None;
                action->setText((packet&15)==6?tr("Saved"):(packet&15)==8?tr("No frames"):tr("Save failed"));
            }
            return;
        }
        if(wasSaving) next=0;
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
        if(restartAfterExit) next=armGetSystemTick()+armNsToTicks(150000000);
        const bool enabled=online && info.enabled;
        refreshModule();
        const unsigned seconds=omnirec::countdown(info.config);
        const std::string start=seconds?tr("Start recording"):tr("Record now");
        action->isLocked=!enabled;
        options->isLocked=starting || (online?bool(info.active):!absent);
        action->clearTextColor();
        action->icon=!enabled || !info.active?RecordButton::Icon::Start:
                     info.active==2?RecordButton::Icon::None:RecordButton::Icon::Stop;
        action->setText(!enabled?tr("Start recording"):online&&info.active==2?tr("Cancel countdown"):online&&info.active?tr("Stop and save"):start);
        const bool disabled=!starting && (absent || (online && !info.enabled));
        action->setValue(enabled && info.active==2?"":enabled?recordingShortcut(info.config):
                         disabled?tr("Enable module"):starting?tr("Starting"):"",!disabled);
        if(disabled) action->setValueColor(tsl::Color(15,3,4,15));
        else action->clearValueColor();
        if(showSnapshot() && info.active) options->setValue(tr("After recording"),true);
        else options->setValue(ult::DROPDOWN_SYMBOL);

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
