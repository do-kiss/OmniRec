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
inline unsigned number(View v) {
    if(v.empty() || v.size()>4) return ~0u;
    unsigned n=0;
    for(char c:v) {
        if(c<'0' || c>'9') return ~0u;
        n=n*10+c-'0';
    }
    return n;
}
// Dedicated settings command payloads, outside the valid tap interval range.
inline constexpr uint64_t LogOff=0xf100000000000000ULL,LogOn=LogOff+1;
struct Config {
    Preferences recording{};
    bool showNames=true,logging=false;
    feedback::Profile controller{};
    bool rightTime=false;
};
inline constexpr Config DefaultConfig{};
static_assert([] {
    for(unsigned i=0;i<feedback::Count;i++)
        if(!DefaultConfig.controller.scenes[i].valid(i)) return false;
    return true;
}());
inline constexpr const char *scenes[]={"start","recording","saved","cancelled","failed","countdown"};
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
inline bool decode(View text,Config& out) {
    bool showNames=true,logging=false;
    bool rightTime=false;
    feedback::Profile profile{};
    Preferences prefs{};
    auto& raw=prefs.config;
    uint64_t seen=0;
    unsigned basis=0,format=0;
    auto read=[&](View section,View key,View v) {
        unsigned field=0;
        const auto n=number(v);
        const auto flag=choice(v,flags);
        if(section=="recording") {
            if(key=="format" && (v=="mp4" || v=="mkv")) {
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
        } else if(section=="shortcut") {
            if(key=="replay" && choice(v,replayModes)<3) {
                field=17; prefs.replay=choice(v,replayModes);
            } else if(key=="tap_interval_ms" && n>=GapMin && n<=gapMs(GapMaxStep) && (n-GapMin)%GapStep==0) {
                field=19; prefs.gapStep=(n-GapMin)/GapStep;
            } else if(key=="system_capture" && flag<2) {
                field=18; // Obsolete switch has no click-count meaning.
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
    if(!parse(text,read) || (seen&0xfffe)!=0xfffe) return false;
    raw|=(basis*names::Styles+format)<<24;
    if(!valid(raw)) return false;
    out={prefs,showNames,logging,profile,rightTime};
    return true;
}
inline bool encode(const Config& config,char *buf,size_t capacity) {
    const auto& prefs=config.recording;
    const auto raw=prefs.config,rule=naming(raw);
    if(!valid(raw) || prefs.countdownAlpha>100 || prefs.replay>2 || prefs.gapStep>GapMaxStep) return false;
    auto enabled=[&](VideoLayer layer){return flags[bool(prefs.layers&layerBit(layer))];};
    int n=std::snprintf(buf,capacity,
        "[recording]\nquality = %s\nresolution = %u\nfps = %u\naudio = %s\nformat = %s\ninclude_menu = %s\ninclude_overlays = %s\ninclude_badge = %s\ninclude_volume = %s\ninclude_quick_settings = %s\ninclude_power_menu = %s\n\n"
        "[shortcut]\nbuttons = %s\nhold_ms = %u\nreplay = %s\ntap_interval_ms = %u\n\n"
        "[display]\ncountdown_seconds = %u\ncountdown_transparency = %u\n"
        "capsule_enabled = %s\ncapsule_position = %s\ncapsule_transparency = %u\n\n"
        "[filename]\nbasis = %s\nstyle = %s\nprefix = %s\n\n[history]\nsecond_line = %s\ntop_right = %s\n\n[diagnostics]\nlogging = %s\n",
        qualities[raw&3],resolution(raw),fps(raw),flags[!(raw&8)],prefs.mp4?"mp4":"mkv",
        enabled(VideoLayer::Menu),enabled(VideoLayer::Overlays),enabled(VideoLayer::Badge),
        enabled(VideoLayer::Volume),enabled(VideoLayer::Quick),enabled(VideoLayer::Power),
        keys[modeOf(raw)],holdMs(raw),replayModes[prefs.replay],gapMs(prefs.gapStep),countdown(raw),prefs.countdownAlpha,
        flags[!(raw&256)],positions[position(raw)],transparency(raw),
        bases[names::basis(rule)],styles[names::style(rule)],flags[names::prefixed(rule)],
        config.showNames?"filename":"duration",config.rightTime?"duration":"size",flags[config.logging]);
    if(n<=0 || size_t(n)>=capacity) return false;
    for(unsigned i=0;i<feedback::Count;i++) {
        const auto e=config.controller.scenes[i];
        if(!e.valid(i)) return false;
        const char count[]={char('0'+e.repeats),0};
        const char *play=e.cadence==feedback::Once?"once":e.cadence==feedback::EachSecond?"each_second":count;
        int wrote=std::snprintf(buf+n,capacity-n,"%s%s = %s,%u,%s,%s,%u,%u\n",
            i?"":"\n[controller]\n; rumble, strength, light, repeats (countdown: once/each_second), brightness, speed (1-5)\n",scenes[i],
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
template<class FS> bool readConfig(Config& out) {
    char text[1024];
    const auto n=FS::read(file,text,sizeof text);
    return n && decode({text,n},out);
}
template<class FS> bool save(const Config& config) {
    char text[1024];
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
template<class FS> bool setEffect(unsigned scene,feedback::Effect e) {
    Config config{};
    if(!e.valid(scene) || !load<FS>(config)) return false;
    config.controller.scenes[scene]=e;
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
