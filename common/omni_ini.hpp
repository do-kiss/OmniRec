#pragma once
#include "control.h"
#include "features.hpp"
#include "feedback.hpp"
#include <string_view>
namespace omnirec::ini {
using View=std::string_view;
inline constexpr const char *keys[]={"off","ZL+ZR+DDOWN","L+R+DDOWN","LS+RS","MINUS+DDOWN","CAPTURE","ZL+ZR+DRIGHT","ZL+ZR+DUP","ZL+ZR+DLEFT","L+R+DRIGHT","L+R+DUP","L+R+DLEFT","L+DDOWN","R+DDOWN","ZL+ZR+PLUS","L+R+PLUS","ZL+ZR+MINUS","L+R+MINUS","ZL+MINUS","ZR+MINUS","ZL+PLUS","ZR+PLUS","MINUS+PLUS","L+DDOWN+RS","L+R+LS","L+R+RS","ZL+ZR+LS","ZL+ZR+RS","ZL+ZR+L","ZL+ZR+R","ZL+ZR+LS+RS"};
static_assert(sizeof keys/sizeof *keys==omnirec::KeyCount);
inline constexpr const char *qualities[]={"high","medium","low"};
inline constexpr const char *positions[]={"top_left","top_center","top_right","bottom_left","bottom_center","bottom_right"};
inline constexpr const char *bases[]={"start","end","duration","start_end"};
inline constexpr const char *styles[]={"standard","compact","full"};
inline constexpr const char *replayModes[]={"disabled","double","triple"};
inline constexpr const char *actions[]={"record","pause","replay"};
inline constexpr const char *triggers[]={"off","tap","hold"};
inline constexpr const char *flags[]={"false","true"};

inline View trim(View s) {
    auto start=s.find_first_not_of(" \t\r");
    return start==View::npos?View{}:s.substr(start,s.find_last_not_of(" \t\r")-start+1);
}
template<class Apply> bool parse(View text,Apply apply) {
    if(text.find('\0')!=View::npos) return false;
    View section;
    while(!text.empty()) {
        const auto end=text.find('\n');
        const auto line=trim(text.substr(0,end));
        text=end==View::npos?View{}:text.substr(end+1);
        if(line.empty() || line.front()=='#' || line.front()==';') continue;
        if(line.front()=='[' && line.back()==']') {
            section=trim(line.substr(1,line.size()-2));
            continue;
        }
        const auto eq=line.find('=');
        if(eq==View::npos || !apply(section,trim(line.substr(0,eq)),trim(line.substr(eq+1)))) return false;
    }
    return true;
}
template<size_t N> unsigned choice(View v,const char *const (&values)[N]) {
    for(unsigned i=0;i<N;i++) if(v==values[i]) return i;
    return N;
}
inline unsigned number(View v,unsigned digits=4) {
    if(v.empty() || v.size()>digits) return ~0u;
    unsigned n=0;
    for(char c:v) {
        if(c<'0' || c>'9') return ~0u;
        n=n*10+c-'0';
    }
    return n;
}
// Dedicated settings command payloads, outside the valid tap interval range.
inline constexpr uint64_t LogOff=0xf100000000000000ULL,LogOn=LogOff+1;
inline constexpr uint64_t BootOff=0xec00000000000000ULL,BootOn=BootOff+1;
// Only persist the line the user changed. A temporary change to the other
// line during recording must not leak into a later idle edit.
constexpr uint64_t historyRequest(bool right,bool value) {
    return (0xebULL<<56)|(uint64_t(right)<<1)|uint64_t(value);
}
constexpr bool viewRequest(uint64_t request) {
    return (request>>56)==timer::PicksOption || (request&~3ULL)==historyRequest(false,false);
}
struct Config {
    Preferences recording{};
    bool showNames=true,logging=false;
    // Keep the editable profile intact across preset and off selections.
    feedback::Profile controller=feedback::Preset;
    bool rightTime=false;
    timer::QuickPicks timerPicks{};
    feedback::Mode feedbackMode=feedback::Mode::Default;
};
inline constexpr Config DefaultConfig{};
static_assert([] {
    for(unsigned i=0;i<feedback::Count;i++)
        if(!DefaultConfig.controller.scenes[i].valid(i)) return false;
    return true;
}());
inline constexpr const char *scenes[]={"start","recording","saved","cancelled","failed","countdown",
                                       "pause","paused","resume"};
static_assert(sizeof scenes/sizeof *scenes==feedback::Count);
static_assert(29+feedback::Count<39); // Bit 39 selects the feedback mode, shortcuts start at 40.
inline constexpr const char *feedbackModes[]={"default","custom","off"};
inline constexpr const char *motors[]={"off","short","long","double","triple"};
inline constexpr const char *lights[]={"off","single","double","triple","breathe","heartbeat","rapid","solid","slow"};
inline bool readEffect(View v,unsigned scene,feedback::Effect& e) {
    feedback::Effect result{};
    View part[6]{};
    for(unsigned i=0;i<6;i++) {
        auto end=v.find(',');
        if(i==5 && end!=View::npos) return false;
        part[i]=trim(v.substr(0,end));
        if(end==View::npos) {
            if(i!=3 && i!=5) return false;
            if(i==5) {
                const auto brightness=number(part[4]),speed=number(part[5]);
                if(!brightness || brightness>15 || !speed || speed>feedback::speeds) return false;
                result.brightness=brightness;
                result.speed=speed-1;
            }
            break;
        }
        v.remove_prefix(end+1);
    }
    auto strength=number(part[1]),times=number(part[3]);
    if(scene==feedback::Countdown) {
        if(part[3]=="once") result.cadence=feedback::Once;
        else if(part[3]=="each_second") result.cadence=feedback::EachSecond;
        else return false;
        times=1;
    }
    if(strength>100 || times>5) return false;
    result.motor=choice(part[0],motors);
    result.light=choice(part[2],lights);
    result.strength=strength;
    result.repeats=times;
    if(!result.valid(scene)) return false;
    e=result;
    return true;
}
inline constexpr const char *layerKeys[]={"include_menu","include_overlays","include_badge","include_volume","include_quick_settings","include_power_menu"};
static_assert(sizeof layerKeys/sizeof *layerKeys==LayerCount);
inline bool readBinding(View v,shortcut::Binding& b) {
    View part[4];
    for(unsigned i=0;i<4;i++) {
        const auto comma=v.find(',');
        if((comma==View::npos)!=(i==3)) return false;
        part[i]=trim(v.substr(0,comma));
        if(i<3) v.remove_prefix(comma+1);
    }
    const auto ms=number(part[2]),taps=number(part[3]);
    if(ms<500 || ms>3000 || ms%500 || (taps!=2 && taps!=3)) return false;
    b={uint8_t(choice(part[0],keys)),uint8_t(choice(part[1],triggers)),uint8_t(ms/500),uint8_t(taps)};
    return b.valid();
}
inline constexpr const char *timerChoices[]={"5min","10min","15min","30min","60min","custom_1","custom_2","custom_3","none"};
inline constexpr const char *timerSlots[]={"custom_1_seconds","custom_2_seconds","custom_3_seconds"};
static_assert(sizeof timerChoices/sizeof *timerChoices==timer::QuickPicks::Count+1);
static_assert(sizeof timerSlots/sizeof *timerSlots==timer::QuickPicks::Custom);
inline constexpr size_t ConfigBytes=1280;
inline bool decode(View text,Config& out) {
    bool showNames=true,logging=false;
    bool rightTime=false;
    feedback::Profile profile=feedback::Preset;
    auto feedbackMode=feedback::Mode::Default;
    Preferences prefs{};
    unsigned oldPause=2,oldStep=0,oldReplay=1;
    auto& raw=prefs.config;
    uint64_t seen=0;
    unsigned basis=0,format=0;
    timer::QuickPicks picks{};
    auto read=[&](View section,View key,View v) {
        unsigned field=0;
        const auto n=number(v,(key=="stop_seconds" || section=="timer")?5:4);
        const auto flag=choice(v,flags);
        if(section=="recording") {
            if(key=="stop_seconds" && timer::valid(n)) {
                field=44; prefs.stopSeconds=n;
            } else if(key=="format" && (v=="mp4" || v=="mkv")) {
                field=16; prefs.mp4=v=="mp4";
            } else if(const auto layer=choice(key,layerKeys); layer<LayerCount && flag<2) {
                field=21+layer;
                prefs.layers=(prefs.layers&~(1u<<layer))|(flag<<layer);
            } else if(key=="quality") {
                const auto q=choice(v,qualities);
                if(q>2) return false;
                field=1; raw=(raw&~3u)|q;
            } else if(key=="resolution" && (n==720 || n==1080)) {
                field=2; if(n==1080) raw|=4;
            } else if(key=="fps" && (n==30 || n==60)) {
                field=3; if(n==30) raw|=128;
            } else if(key=="audio" && flag<2) {
                field=4; if(!flag) raw|=8;
            }
        } else if(section=="timer") {
            if(key=="selected") {
                const auto index=choice(v,timerChoices);
                if(index>timer::QuickPicks::None) return false;
                field=45; picks.selected=index;
            } else if(const auto i=choice(key,timerSlots); i<timer::QuickPicks::Custom && n && timer::valid(n)) {
                field=46+i; picks.custom[i]=n;
            }
        } else if(section=="shortcut") {
            if(key=="replay" && choice(v,replayModes)<3) {
                field=17; oldReplay=choice(v,replayModes);
            } else if(const auto index=choice(key,actions); index<shortcut::Count) {
                field=40+index;
                if(!readBinding(v,prefs.bindings.action[index])) return false;
            } else if(key=="tap_interval_ms" && n>=GapMin && n<=gapMs(GapMaxStep) && (n-GapMin)%GapStep==0) {
                field=19; prefs.gapStep=(n-GapMin)/GapStep;
            } else if(key=="system_capture" && flag<2) {
                field=18; // Obsolete switch has no click-count meaning.
            } else if(key=="pause_buttons") {
                const auto mode=choice(v,keys);
                if(mode>=KeyCount || mode==Capture || !mode) return false;
                field=28+feedback::Count; oldPause=mode;
            } else if(key=="pause_hold_ms" && n<=3000 && n%500==0) {
                field=29+feedback::Count; oldStep=n/500;
            } else if(key=="buttons") {
                const auto mode=choice(v,keys);
                if(mode>=KeyCount) return false;
                field=5; raw=withMode(raw,mode);
            } else if(key=="hold_ms" && n<=3000 && n%500==0) {
                field=6; raw=withHoldStep(raw,n/500);
            }
        } else if(section=="display") {
            if(key=="countdown_seconds" && n<=5) {
                field=7; raw=withCountdown(raw,n);
            } else if(key=="countdown_transparency" && n<=100) {
                field=8; prefs.countdownAlpha=n;
            } else if(key=="capsule_enabled" && flag<2) {
                field=9; if(!flag) raw|=256;
            } else if(key=="capsule_position") {
                const auto pos=choice(v,positions);
                if(pos>=6) return false;
                field=10; raw=withPosition(raw,pos);
            } else if(key=="capsule_transparency" && n<=100) {
                field=11; raw=withTransparency(raw,n);
            }
        } else if(section=="controller" && key=="mode") {
            const auto mode=choice(v,feedbackModes);
            if(mode>unsigned(feedback::Mode::Off)) return false;
            feedbackMode=feedback::Mode(mode);
            field=39;
        } else if(section=="controller") {
            const auto index=choice(key,scenes);
            if(index>=feedback::Count || !readEffect(v,index,profile.scenes[index])) return false;
            field=27+index;
        } else if(section=="diagnostics" && key=="logging" && flag<2) {
            field=20; logging=flag!=0;
        } else if(section=="history" && key=="second_line" && (v=="duration" || v=="filename")) {
            field=15; showNames=v=="filename";
        } else if(section=="history" && key=="top_right" && (v=="duration" || v=="size")) {
            field=27+feedback::Count; rightTime=v=="duration";
        } else if(section=="filename") {
            if(key=="basis") {
                const auto b=choice(v,bases);
                if(b>=names::Bases) return false;
                field=12; basis=b;
            } else if(key=="style") {
                const auto style=choice(v,styles);
                if(style>=names::Styles) return false;
                field=13; format=style;
            } else if(key=="prefix" && flag<2) {
                field=14; if(!flag) raw|=0x80000000u;
            }
        }
        if(!field || (seen&(1ull<<field))) return false;
        seen|=1ull<<field;
        return true;
    };
    if(!parse(text,read) || (seen&0xff9e)!=0xff9e) return false;
    if(seen&(7ull<<40)) {
        if(((seen>>40)&7)!=7 || (seen&(0x60ull|(1ull<<17)|(3ull<<(28+feedback::Count))))) return false;
    } else {
        // Existing INIs store the start key and a single replay gesture.
        if((seen&0x60)!=0x60) return false;
        auto& a=prefs.bindings.action;
        if(modeOf(raw)) a[0].key=modeOf(raw);
        if(modeOf(raw) && holdStep(raw)) a[0].step=holdStep(raw);
        else a[0].trigger=shortcut::Off;
        if(oldStep || oldReplay!=1 || !a[0].capture()) {
            a[1]={uint8_t(oldPause),oldStep?shortcut::Long:shortcut::Off,uint8_t(oldStep?oldStep:3),2};
            a[2].trigger=oldReplay && a[0].capture()?shortcut::Tap:shortcut::Off;
            if(oldReplay) a[2].taps=oldReplay+1;
        }
    }
    if(!prefs.bindings.valid()) return false;
    raw=showRecord(raw,prefs.bindings.action[0]);
    raw|=(basis*names::Styles+format)<<24;
    if(!valid(raw)) return false;
    out={prefs,showNames,logging,profile,rightTime,picks,feedbackMode};
    return true;
}
inline bool encode(const Config& config,char *buf,size_t capacity) {
    const auto& prefs=config.recording;
    const auto raw=prefs.config,rule=naming(raw);
    if(!valid(raw) || !prefs.bindings.valid() || !timer::valid(prefs.stopSeconds) || prefs.countdownAlpha>100 || prefs.gapStep>GapMaxStep) return false;
    const auto& picks=config.timerPicks;
    if(!picks.valid() || config.feedbackMode>feedback::Mode::Off) return false;
    auto enabled=[&](VideoLayer layer){return flags[bool(prefs.layers&layerBit(layer))];};
    const auto& a=prefs.bindings.action;
    int n=std::snprintf(buf,capacity,
        "[recording]\nquality = %s\nstop_seconds = %u\nresolution = %u\nfps = %u\naudio = %s\nformat = %s\ninclude_menu = %s\ninclude_overlays = %s\ninclude_badge = %s\ninclude_volume = %s\ninclude_quick_settings = %s\ninclude_power_menu = %s\n\n"
        "[timer]\nselected = %s\ncustom_1_seconds = %u\ncustom_2_seconds = %u\ncustom_3_seconds = %u\n\n"
        "[shortcut]\nrecord = %s,%s,%u,%u\npause = %s,%s,%u,%u\nreplay = %s,%s,%u,%u\ntap_interval_ms = %u\n\n"
        "[display]\ncountdown_seconds = %u\ncountdown_transparency = %u\n"
        "capsule_enabled = %s\ncapsule_position = %s\ncapsule_transparency = %u\n\n"
        "[filename]\nbasis = %s\nstyle = %s\nprefix = %s\n\n[history]\nsecond_line = %s\ntop_right = %s\n\n[diagnostics]\nlogging = %s\n\n"
        "[controller]\nmode = %s\n; rumble, strength, light, repeats/cadence, brightness, speed\n",
        qualities[raw&3],unsigned(prefs.stopSeconds),resolution(raw),fps(raw),flags[!(raw&8)],prefs.mp4?"mp4":"mkv",
        enabled(VideoLayer::Menu),enabled(VideoLayer::Overlays),enabled(VideoLayer::Badge),
        enabled(VideoLayer::Volume),enabled(VideoLayer::Quick),enabled(VideoLayer::Power),
        timerChoices[picks.selected],unsigned(picks.custom[0]),unsigned(picks.custom[1]),unsigned(picks.custom[2]),
        keys[a[0].key],triggers[a[0].trigger],unsigned(a[0].step*500),unsigned(a[0].taps),
        keys[a[1].key],triggers[a[1].trigger],unsigned(a[1].step*500),unsigned(a[1].taps),
        keys[a[2].key],triggers[a[2].trigger],unsigned(a[2].step*500),unsigned(a[2].taps),
        gapMs(prefs.gapStep),countdown(raw),prefs.countdownAlpha,
        flags[!(raw&256)],positions[position(raw)],transparency(raw),
        bases[names::basis(rule)],styles[names::style(rule)],flags[names::prefixed(rule)],
        config.showNames?"filename":"duration",config.rightTime?"duration":"size",flags[config.logging],
        feedbackModes[unsigned(config.feedbackMode)]);
    if(n<=0 || size_t(n)>=capacity) return false;
    for(unsigned i=0;i<feedback::Count;i++) {
        const auto e=config.controller.scenes[i];
        if(!e.valid(i)) return false;
        const char count[]={char('0'+e.repeats),0};
        const char *play=e.cadence==feedback::Once?"once":e.cadence==feedback::EachSecond?"each_second":count;
        int wrote=std::snprintf(buf+n,capacity-n,"%s = %s,%u,%s,%s,%u,%u\n",scenes[i],
            motors[e.motor],unsigned(e.strength),lights[e.light],play,unsigned(e.brightness),unsigned(e.speed+1));
        if(wrote<=0 || size_t(wrote)>=capacity-n) return false;
        n+=wrote;
    }
    return true;
}
inline constexpr const char *file=OMNI_CONFIG_DIR "/config.ini";
inline constexpr const char *temp=OMNI_CONFIG_DIR "/config.ini.tmp";
inline constexpr const char *backup=OMNI_CONFIG_DIR "/config.ini.bak";

// FAT rename cannot replace an existing destination. Keep the committed file
// until its replacement has been flushed, and recover interrupted commits.
template<class FS> bool recover() {
    if(FS::missing(file) && !FS::missing(backup)) return FS::move(backup,file);
    return true;
}
template<class FS> bool readConfig(Config& out,const char *path=file) {
    char text[ConfigBytes];
    const auto n=FS::read(path,text,sizeof text);
    return n && decode({text,n},out);
}
// Browsing never creates a file or renames a backup, even if the live INI
// disappears. Only initialization and an accepted edit may repair it.
template<class FS> bool inspect(Config& out) {
    if(!FS::missing(file)) return readConfig<FS>(out);
    if(!FS::missing(backup)) return readConfig<FS>(out,backup);
    out=DefaultConfig;
    return true;
}
template<class FS> bool save(const Config& config) {
    char text[ConfigBytes];
    if(!encode(config,text,sizeof text) || !recover<FS>()) return false;
    if(!FS::missing(temp) && !FS::remove(temp)) return false;
    if(!FS::write(temp,text)) return false;
    const bool existing=!FS::missing(file);
    if(existing) {
        if(!FS::missing(backup) && !FS::remove(backup)) return false;
        if(!FS::move(file,backup)) return false;
    }
    if(!FS::move(temp,file)) {
        if(existing) FS::move(backup,file);
        return false;
    }
    if(existing) FS::remove(backup);
    return true;
}
template<class FS> bool load(Config& config) {
    FS::prepare();
    if(!recover<FS>()) return false;
    if(!FS::missing(file)) return readConfig<FS>(config);
    config=DefaultConfig;
    return save<FS>(config);
}
template<class FS> bool setFeedbackMode(feedback::Mode mode,feedback::Profile *active=nullptr) {
    Config config{};
    if(mode>feedback::Mode::Off || !load<FS>(config)) return false;
    config.feedbackMode=mode;
    if(!save<FS>(config)) return false;
    if(active) *active=feedback::effective(mode,config.controller);
    return true;
}
template<class FS> bool setEffect(unsigned scene,feedback::Effect e) {
    Config config{};
    if(!e.valid(scene) || !inspect<FS>(config) || config.feedbackMode!=feedback::Mode::Custom) return false;
    config.controller.scenes[scene]=e;
    return save<FS>(config);
}
template<class FS> bool saveView(uint64_t request) {
    if(!viewRequest(request)) return false;
    const bool timerEdit=(request>>56)==timer::PicksOption;
    const auto picks=timer::unpackPicks(request);
    if(timerEdit && !picks.valid()) return false;
    Config config{};
    if(!load<FS>(config)) return false;
    if(timerEdit) {
        if(config.timerPicks==picks) return true;
        config.timerPicks=picks;
    } else {
        bool& line=(request&2)?config.rightTime:config.showNames;
        if(line==bool(request&1)) return true;
        line=request&1;
    }
    return save<FS>(config);
}
// The overlay issues settings IPC synchronously. Read the other sections from
// disk on every edit so an offline history change survives the next recorder edit.
template<class FS> bool change(const Preferences *prefs,const bool *names,const bool *logging=nullptr) {
    Config config{};
    if(!load<FS>(config)) return false;
    if(prefs) config.recording=*prefs;
    if(names) config.showNames=*names;
    if(logging) config.logging=*logging;
    return save<FS>(config);
}
}
