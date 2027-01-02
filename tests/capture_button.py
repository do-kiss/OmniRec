"""Exercise the real capture controller against simulated HID service calls."""
from pathlib import Path
import subprocess, tempfile
source=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source/capture_button.hpp'
body=source.read_text()
early=(source.parents[3]/'sysmodules/omnirec-launch/source/early.cpp').read_text()
boot=early[early.index('constinit MappingOwnership bootOwner'):early.index('void serve(void *)')]
boot+=early[early.index('extern "C" void PrepareBootMapping'):early.index('extern "C" void ReportMappingFailure')]
with tempfile.TemporaryDirectory() as d:
    (Path(d)/'boot_actual.hpp').write_text(boot)
    (Path(d)/'boot_mapping.inc').write_text(Path(__file__).with_name('boot_mapping.inc').read_text())
    cpp=Path(d)/'capture.cpp'
    cpp.write_text('''
#include "mapping_result.h"
#include <cassert>
#include <mutex>
#include <atomic>
#include <functional>
#include <thread>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <cstring>
#include <cstdio>
#include "omni_ini.hpp"
using u32=unsigned;using s32=int;
using HidsysUniquePadType=unsigned;
using HidNpadInterfaceType=unsigned;
constexpr unsigned HidsysUniquePadType_DebugPadController=4,HidNpadIdType_Handheld=32,HidNpadInterfaceType_Unknown4=4;
struct HidsysUniquePadId{uint64_t id;};
struct BtdrvAddress{unsigned char address[6];};
constexpr unsigned HidcfgDigitalButtonAssignment_Invalid=22,HidcfgDigitalButtonAssignment_CaptureButton=21,
 HidsysUniquePadType_Embedded=0,HidsysUniquePadType_LeftController=3,HidsysUniquePadType_FullKeyController=1;
struct Config {unsigned hardware_button_capture=21,other=9;};
struct Device{unsigned type;bool connected=true;Config map;};
Device dev[]={{3},{2},{1},{0}};
std::map<std::string,std::string> files;
bool disk=true;
struct FS {
    static void prepare(){}
    static bool missing(const char*f){return !files.count(f);}
    static bool remove(const char*f){return files.erase(f);}
    static bool move(const char*a,const char*b){
        if(!missing(b))return false;
        files[b]=files.at(a);return remove(a);
    }
    static bool write(const char*f,std::string_view t){if(disk)files[f]=t;return disk;}
    static size_t read(const char*f,void*out,size_t size){
        auto& v=files.at(f);if(v.size()>size)return 0;
        memcpy(out,v.data(),v.size());return v.size();
    }
};
int sys=0,failPad=-1,ignored=-1;
int hidsysInitialize(){++sys;return 0;}
void hidsysExit(){--sys;}
std::function<void()> duringScan;
int hidsysGetUniquePadIds(HidsysUniquePadId* ids,int,int *n){
    if(duringScan) duringScan();
    *n=0;for(int i=0;i<4;i++)if(dev[i].connected)ids[(*n)++]={uint64_t(i)};return 0;
}
int probeCount=0;
bool handheldOnly=false;
unsigned handheldBus=4;
bool handheldRoute=true,embeddedError=false,embeddedSupported=true;
int embeddedWrites=0;
int hidsysGetUniquePadInterface(HidsysUniquePadId,unsigned *bus){*bus=handheldBus;return 0;}
int hidsysGetUniquePadsFromNpad(unsigned id,HidsysUniquePadId *ids,int cap,int *n){
    assert(id==32 && cap==2); ++probeCount;
    *n=handheldRoute && (dev[3].connected || handheldOnly)?1:0;
    if(*n)ids[0]={3};
    return 0;
}
int hidsysGetUniquePadType(HidsysUniquePadId id,unsigned *type){*type=dev[id.id].type;return 0;}
int hidsysGetUniquePadBluetoothAddress(HidsysUniquePadId id,BtdrvAddress* a){a->address[0]=id.id+1;return 0;}
int hidsysIsCustomButtonConfigSupported(HidsysUniquePadId id,bool* out){*out=id.id!=3 || embeddedSupported;return 0;}
int get(HidsysUniquePadId id,Config* c){*c=dev[id.id].map;return 0;}
int set(HidsysUniquePadId id,Config* c){
    if(failPad==id.id)return 1;
    if(ignored!=id.id)dev[id.id].map=*c;
    return 0;
}
bool customFlag=true,readFailure=false;
int hidsysIsUsingCustomButtonConfig(HidsysUniquePadId,bool* out){*out=customFlag;return readFailure;}
int isDefault(const Config* cfg,bool* out){
    *out=cfg->hardware_button_capture==21 && cfg->other==9;return 0;
}
auto hidsysIsDefaultButtonConfigEmbedded=isDefault,hidsysIsDefaultButtonConfigLeft=isDefault,
     hidsysIsDefaultButtonConfigFull=isDefault;
using HidcfgButtonConfigEmbedded=Config;
using HidcfgButtonConfigLeft=Config;
using HidcfgButtonConfigFull=Config;
int hidsysGetHidButtonConfigEmbedded(HidsysUniquePadId id,Config* c){
    assert(id.id==3);
    return embeddedError?1:get(id,c);
}
int hidsysSetHidButtonConfigEmbedded(HidsysUniquePadId id,Config* c){
    assert(id.id==3);++embeddedWrites;
    return set(id,c);
}
auto hidsysGetHidButtonConfigLeft=get,hidsysGetHidButtonConfigFull=get;
auto hidsysSetHidButtonConfigLeft=set,hidsysSetHidButtonConfigFull=set;
#include <cstdint>
using u64=uint64_t;
using u8=uint8_t;
namespace ams::os {using SdkMutex=std::mutex;}
int smOpens=0;
struct SmUse {SmUse(){++smOpens;}bool ok(){return true;}};
void LogLine(const char*,...){}
constexpr auto HiddbgNpadButton_Capture=1<<19,HidNpadButton_L=1<<6;
struct HiddbgHdlsSessionId {};
struct HiddbgHdlsStateList {
    int total_entries;
    struct {struct {u64 handle;} handle;struct {u64 buttons;unsigned char indicator;} state;struct {unsigned deviceType,npadInterfaceType;} device;} entries[16];
} data;
int users=0,buffers=0,error=0;

bool R_FAILED(int code){return code!=0;}
int pulses=0,neutral=0,releaseErrors=0;
bool down=false;
namespace ams {
struct TimeSpan {static int FromMilliSeconds(int ms){return ms;}};
namespace os {void SleepThread(int ms){assert(ms==60 && down);}}
}
int* hiddbgGetServiceSession(){assert(users==1);return &users;}
std::function<void()> duringPulse;
int serviceDispatchIn(int*,int cmd,u64 state){
    assert(cmd==131);
    if(state){assert(!down);down=true;++pulses;if(duringPulse) duringPulse();}
    else{down=false;++neutral;}
    return 0;
}
int serviceDispatch(int*,int cmd){
    assert(cmd==132);
    if(releaseErrors>0){--releaseErrors;return 1;}
    down=false;return 0;
}
int hiddbgInitialize(){if(error==1)return 1; ++users;return 0;}
void hiddbgExit(){assert(--users==0);}
int hiddbgAttachHdlsWorkBuffer(void*,void*p,int n){
    assert(uintptr_t(p)%4096==0 && n==4096);
    if(error==2)return 1;
    ++buffers;return 0;
}
int hiddbgDumpHdlsStates(HiddbgHdlsSessionId,HiddbgHdlsStateList* p){
    assert(buffers==1);*p=data;return error==3;
}
int hiddbgReleaseHdlsWorkBuffer(HiddbgHdlsSessionId){
    assert(--buffers==0);return 0;
}
#include "mapping_ownership.hpp"
'''+body[body.index('namespace ams::'):]+'''
#include "boot_mapping.inc"
int main(){
    using Button=ams::mitm::applet::CaptureButton<FS>;
    Button button{};
    assert(button.retainLightService() && sys==1 && smOpens==1);
    hidsysExit();
    data.total_entries=2;
    data.entries[0].handle.handle=100;
    data.entries[1].handle.handle=101;
    data.entries[2].handle.handle=102;
    auto &bits=data.entries[1].state.buttons;
    auto& left=dev[0].map.hardware_button_capture;
    left=6; // previously mapped to L
    auto& full=dev[2].map.hardware_button_capture;
    auto& builtin=dev[3].map.hardware_button_capture;
    builtin=22; // user already disabled it
    for(auto& device:dev)device.connected=false;
    assert(button.set(true,true) && files.empty());
    assert(button.wantsMapping() && !button.active() && button.needsPoll());
    const int before=smOpens;
    assert(button.retainLightService() && sys==2 && smOpens==before);
    hidsysExit();
    for(auto& device:dev)device.connected=true;
    assert(button.set(true,true) && left==22 && full==22);
    bootTest::check();
    assert(button.mappingResult({0})==MappingUnowned); // previously mapped to L
    assert(button.mappingResult({1})==MappingUnsupported);
    assert(button.mappingResult({3})==MappingUnowned); // disabled by user
    assert(button.mappingResult({2})==MappingCaptureOnly && full==22);
    // Force HOME to query while the periodic scan holds mappingLock.
    auto scan=[&](MappingResult expected,bool disable=true) {
        bool ran=false;
        duringScan=[&]{
            std::thread home([&]{
                bool hit=false;
                assert(button.mappingResult({2},&hit)==expected && hit==(expected!=MappingBusy));
                assert(button.mappingResult({99},&hit)==MappingBusy && !hit);
                if(disable) {
                    assert(button.mappingResult({0},&hit)==MappingUnowned && hit);
                    assert(button.mappingResult({1},&hit)==MappingUnsupported && hit);
                }
                ran=true;
            });
            home.join();
        };
        assert(button.set(disable,true) && ran);
        duringScan={};
    };
    scan(MappingCaptureOnly);
    dev[2].map.other=1;
    assert(button.mappingResult({2})==MappingOther);
    scan(MappingOther);
    dev[2].map.other=9;
    scan(MappingOther);
    scan(MappingCaptureOnly);
    dev[2].connected=false;
    assert(button.mappingResult({2})==MappingDisconnected);
    scan(MappingDisconnected);
    dev[2].connected=true;
    scan(MappingBusy); // absent from the last snapshot
    scan(MappingCaptureOnly);
    scan(MappingBusy,false); // shutdown clears cache before restoring mappings
    assert(button.set(true));
    dev[2].map.other=1;
    assert(button.mappingResult({2})==MappingOther && dev[2].map.other==1);
    dev[2].map.other=9;
    dev[2].connected=false;
    assert(button.mappingResult({2})==MappingDisconnected);
    dev[2].connected=true;
    readFailure=true;assert(button.mappingResult({2})==MappingReadError);readFailure=false;
    customFlag=false;assert(button.mappingResult({2})==MappingNotCustom);customFlag=true;
    assert(button.set(false) && button.mappingResult({2})==MappingInactive);
    left=builtin=21;
    assert(button.set(true) && button.mappingResult({0})==MappingCaptureOnly &&
           button.mappingResult({3})==MappingCaptureOnly);
    assert(button.set(false));left=6;builtin=22;
    assert(button.set(true));
    assert(button.set(false) && left==6 && full==21 && files.empty());
    for(error=1;error<=3;error++) {
        assert(!button.set(true) && !users && !sys && !buffers && files.empty());
    }
    error=0;
    disk=false;assert(!button.set(true) && left==6 && full==21);
    disk=true;failPad=2;
    assert(!button.set(true) && left==6 && full==21 && files.empty());
    failPad=-1;ignored=2;
    assert(!button.set(true) && left==6 && full==21 && files.empty());
    ignored=-1;
    assert(button.set(true) && files.size()==2 && left==22 && full==22);
    assert(dev[1].map.hardware_button_capture==21 && builtin==22);
    bits=HiddbgNpadButton_Capture;
    bool fast=false;
    unsigned mode=1,gap=150,event=0,hint=0;
    auto replaySample=[&](Button& target,bool shared,bool allow,u64 t,unsigned mask,unsigned interval) {
        bool held=target.read(shared,allow,t,fast,mask,interval,event,hint,mask);
        if(event) {
            assert(event==mask+1);
            target.replay(t);
        }
        return held;
    };
    auto sample=[&](u64 t,bool held=false,bool shared=false,bool allow=true){
        bits=held?HiddbgNpadButton_Capture:0;
        return replaySample(button,shared,allow,t,mode,gap);
    };
    assert(sample(1,true) && fast);
    assert(!sample(20) && !pulses); // held on entry
    sample(100,true);sample(180);
    sample(330);assert(!pulses);
    sample(331);assert(pulses==1 && down);
    sample(390);assert(down);sample(391);assert(!down);
    // Exact boundary: press by 150 ms, release well after it. No screenshot.
    sample(600,true);sample(660);sample(810,true);sample(1000,true);
    // Simulate HOME issuing 1271 on the service thread while command 131
    // still has the input lock. Check both the mapped and unmodified pads.
    bool checked=false;
    duringPulse=[&]{
        std::thread query([&]{
            assert(button.mappingResult({2})==MappingCaptureOnly);
            assert(button.mappingResult({1})==MappingUnsupported);
            assert(button.mappingResult({0})==MappingUnowned);
            checked=true;
        });
        query.join();
    };
    assert(pulses==1);sample(1130);assert(pulses==2 && down && checked);
    duringPulse=nullptr;
    sample(2129,false,true);assert(down);sample(2130);assert(!down);
    mode=2;sample(2200);
    sample(2210,true);sample(2290);sample(2390,true);sample(2450);
    sample(2800);assert(pulses==2); // incomplete triple
    sample(2900,true);sample(2980);sample(3010,true);sample(3070);
    sample(3120,true);sample(3180);assert(pulses==3 && down);
    sample(4180);assert(!down);
    // A long second press cancels the pending screenshot.
    mode=1;sample(4200);sample(4300,true);sample(4400);sample(4500,true);
    assert(sample(6000,true));sample(6100);sample(6500);assert(pulses==3);
    sample(6600,true);sample(6700);mode=0;sample(7000);assert(pulses==3);
    sample(7100,true);sample(7180);assert(pulses==4 && down);
    releaseErrors=1;sample(7240);assert(!down && neutral==1);
    sample(7300,true);sample(7750);sample(7800,true);sample(8300);assert(pulses==4);
    sample(8400,true,true);sample(8470);sample(8500,true,false,false);sample(8570);
    sample(8600,true);error=3;sample(8650);error=0;sample(8700);assert(pulses==4);
    mode=1;sample(8800);sample(8900,true);sample(8960);sample(9050,true);sample(9120);
    assert(pulses==5 && down);
    dev[0].map.other=7;
    dev[2].connected=false;
    assert(button.set(false) && left==6 && dev[0].map.other==7 && files.size()==1);
    assert(!users && !buffers && !sys && builtin==22);
    assert(!down && sample(9300,false,true) && !fast && pulses==5);
    Button recovery{};
    dev[2].connected=true;
    assert(recovery.set(false) && full==21 && files.empty());
    assert(recovery.set(true));
    left=4; // newer manual edit must win
    assert(!recovery.set(true,true) && left==4 && full==21 && files.empty());
    assert(recovery.set(true));failPad=0;
    assert(!recovery.set(false) && left==22 && files.size()==1);
    failPad=-1;
    assert(recovery.set(false) && left==4 && files.empty());
    builtin=21;
    assert(recovery.set(true) && builtin==22);
    error=3;
    for(int i=0;i<3;i++)assert(!replaySample(recovery,false,true,10000,1,180));
    assert(!recovery.set(true,true) && builtin==21 && left==4 && full==21);
    error=0;
    Button timed{};
    assert(timed.set(true));
    u64 now=11000;
    for(unsigned window:{100u,180u,400u}) {
        auto tick=[&](unsigned dt,bool pressed=false) {
            bits=pressed?HiddbgNpadButton_Capture:0;
            replaySample(timed,false,true,now+=dt,mode,window);
        };
        auto before=pulses;
        mode=1;
        tick(10);tick(20,true);tick(60);tick(window);
        assert(pulses==before);
        tick(1);assert(pulses==++before && down);tick(60);assert(!down);
        for(mode=1;mode<=2;mode++) {
            tick(10);tick(20,true);tick(60);
            for(unsigned i=0;i<mode;i++) {
                tick(window,true);assert(pulses==before);tick(60);
            }
            assert(pulses==++before && down);
            tick(999);assert(down);tick(1);assert(!down);
        }
        mode=0;tick(10);tick(20,true);tick(60);
        assert(pulses==++before && down);tick(60);assert(!down);
    }
    for(unsigned window:{100u,180u,400u}) {
        const int before=pulses;
        auto tick=[&](unsigned dt,bool pressed=false,unsigned id=3) {
            bits=pressed?HiddbgNpadButton_Capture:0;
            timed.read(false,true,now+=dt,fast,3,window,event,hint,id);
            return event;
        };
        auto twice=[&] {
            data.entries[1].state.indicator=3;
            assert(!tick(10));
            assert(!tick(10,true) && !tick(50));
            assert(!tick(window,true) && !tick(50));
        };
        twice();
        data.entries[1].state.indicator=0;
        hint=0;
        assert(!tick(window) && tick(1)==2 && (hint>>16)==3 && !tick(10));
        twice();
        assert(!tick(window,true) && !tick(150,true) && tick(40)==3);
        assert(!tick(window+5));
        twice();
        assert(!tick(window,true) && !tick(500,true) && !tick(30) && !tick(window+10));
        twice();
        assert(!tick(1,false,4) && !tick(window+1,false,4));
        assert(pulses==before);
        assert(!tick(10) && !tick(10,true) && !tick(80) && !tick(window) && !tick(1));
        assert(pulses==before+1 && down);
        assert(!tick(61) && !down);
    }
    assert(timed.set(false));
    // Replay from a chord must not remap Capture or keep services open.
    timed.replay(now);
    assert(users==1 && !buffers && down && !sys);
    timed.read(false,true,now+999,fast,0,180,event,hint,0);
    assert(fast && down);
    timed.read(false,true,now+1000,fast,0,180,event,hint,0);
    assert(!fast && !down && !users && !buffers && !sys);
    assert(!probeCount);
    for(auto& pad:dev)pad.connected=false;
    dev[3].connected=true;
    dev[3].type=5; // Unclassified handheld. Inspect without modifying it.
    Button lite{};
    const auto beforeLite=pulses;
    assert(lite.set(true,true) && !lite.active() && lite.wantsMapping());
    assert(builtin==21 && files.empty() && probeCount==0);
    assert(lite.set(true,true) && probeCount==0);
    auto input=[&](int t,bool held,bool shared=false){
        bits=held?HiddbgNpadButton_Capture:0;
        replaySample(lite,shared,true,t,1,180);
    };
    input(0,false);input(10,true);input(90,false);input(150,true);input(240,false);
    assert(!down && pulses==beforeLite);
    dev[3].type=0;
    assert(lite.set(true,true) && lite.active() && builtin==22 && probeCount==0);
    assert(lite.mappingResult({3})==MappingCaptureOnly);
    input(300,false);input(320,true);input(390,false);input(480,true);input(540,false);
    assert(down && pulses==beforeLite+1);
    input(1540,false);
    assert(!down && lite.set(false) && builtin==21 && files.empty());
    dev[3].type=4;
    const int originalWrites=embeddedWrites;
    handheldBus=1;
    assert(lite.set(true,true) && !lite.active() && files.empty());
    handheldBus=4;
    handheldRoute=false;
    assert(lite.set(true,true) && !lite.active() && files.empty());
    handheldRoute=true;
    embeddedSupported=false;
    assert(lite.set(true,true) && !lite.active() && files.empty());
    embeddedSupported=true;
    embeddedError=true;
    assert(lite.set(true,true) && !lite.active() && files.empty());
    dev[2].connected=true;
    assert(lite.set(true,true) && lite.active() && full==22 && builtin==21);
    assert(lite.set(false) && full==21 && files.empty());
    dev[2].connected=false;
    embeddedError=false;
    builtin=6;
    assert(lite.set(true,true) && !lite.active() && builtin==6 && files.empty());
    assert(lite.set(false) && embeddedWrites==originalWrites);
    builtin=21;
    ignored=3;
    assert(!lite.set(true,true) && builtin==21 && files.empty());
    ignored=-1;
    assert(lite.set(true,true) && lite.active() && builtin==22 && files.size()==1);
    assert(lite.mappingResult({3})==MappingCaptureOnly);
    bootTest::checkLite();
    duringScan=[&]{
        std::thread home([&]{
            bool hit=false;
            assert(lite.mappingResult({3},&hit)==MappingCaptureOnly && hit);
        });
        home.join();
    };
    assert(lite.set(true,true));
    duringScan={};
    const int startPulses=pulses;
    input(2000,false);input(2020,true);input(2100,false);input(2190,true);input(2270,false);
    assert(down && pulses==startPulses+1);
    input(3270,false);
    input(3300,true);input(4900,true);input(5000,false);
    assert(!down && pulses==startPulses+1);
    // Replay the four Lite press/release pairs at their logged timestamps.
    const int edges[][4]={{32811,32939,33006,33125},{34827,34977,35035,35185},
                          {43265,43419,43489,43658},{52837,52981,53018,53164}};
    for(auto& pair:edges) {
        int old=pulses;
        input(pair[0]-10,false);
        input(pair[0],true);input(pair[1],false);
        input(pair[2],true);input(pair[3],false);
        assert(down && pulses==old+1);
        input(pair[3]+999,false);assert(down);
        input(pair[3]+1000,false);assert(!down);
    }
    // Unrelated hotplug between taps is harmless, but two pads cannot
    // combine presses and removal of the source must not emit a screenshot.
    int old=pulses;
    input(55000,false);input(55010,true);input(55080,false);
    data.total_entries=3;
    input(55100,false);input(55140,true);input(55200,false);
    assert(down && pulses==old+1);
    input(56200,false);assert(!down);
    input(56300,false);input(56310,true);input(56380,false);
    data.entries[1].handle.handle=103;
    input(56440,true);input(56500,false);input(56800,false);
    assert(!down && pulses==old+1);
    input(56900,true);input(56960,false);
    data.total_entries=1;
    input(57200,false);assert(!down && pulses==old+1);
    data.total_entries=2;
    data.entries[1].handle.handle=101;
    dev[3].connected=false;
    assert(lite.set(false) && files.size()==1);
    dev[3].connected=true;
    Button afterRestart{};
    assert(afterRestart.set(false) && builtin==21 && files.empty());
    assert(lite.set(false) && builtin==21);
    // A handheld-only ID absent from the global list must not be written.
    dev[3].connected=false;
    handheldOnly=true;
    assert(lite.set(true,true) && !lite.active() && builtin==21 && files.empty());
    assert(lite.set(false));
    handheldOnly=false;
    dev[0].connected=dev[1].connected=true;
    dev[0].map=Config{}; // Restore the default Joy-Con layout after the user-edit test.
    assert(lite.set(true) && lite.active() && left==22);
    assert(lite.mappingResult({0})==MappingCaptureOnly);
    assert(lite.set(false) && left==21);
    assert(!users && !buffers && !sys && files.empty());
}
''')
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',source.parent,cpp,'-o',Path(d)/'test'],check=True)
    subprocess.run([Path(d)/'test'],check=True)
print('Capture: Lite mapping, four double taps, source hotplug, refresh contention, cache invalidation, cold boot ownership and handoff, concurrent HOME replay query, single, double, triple, 100/150/180/400 ms boundaries, disabled replay, long holds, release retry, mapping, raw input, hotplug, user edits, write/readback failures, rollback and restart recovery OK')
