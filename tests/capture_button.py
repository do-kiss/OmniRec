"""Exercise the real capture controller against simulated HID service calls."""
from pathlib import Path
import subprocess, tempfile
source=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source/capture_button.hpp'
body=source.read_text()
early=(source.parents[3]/'sysmodules/omnirec-launch/source/early.cpp').read_text()
boot=early[early.index('constinit MappingOwnership bootOwner'):early.index('void serve(void *)')]
boot+=early[early.index('extern "C" void PrepareBootMapping'):early.index('extern "C" void MappingCounts')]
with tempfile.TemporaryDirectory() as d:
    (Path(d)/'boot_actual.hpp').write_text(boot)
    (Path(d)/'boot_mapping.inc').write_text(Path(__file__).with_name('boot_mapping.inc').read_text())
    cpp=Path(d)/'capture.cpp'
    cpp.write_text('''
#include "mapping_result.h"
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
int hidsysGetUniquePadType(HidsysUniquePadId id,unsigned *type){*type=dev[id.id].type;return 0;}
int hidsysGetUniquePadBluetoothAddress(HidsysUniquePadId id,BtdrvAddress* a){a->address[0]=id.id+1;return 0;}
int hidsysIsCustomButtonConfigSupported(HidsysUniquePadId,bool* out){*out=true;return 0;}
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
auto hidsysGetHidButtonConfigEmbedded=get,hidsysGetHidButtonConfigLeft=get,hidsysGetHidButtonConfigFull=get;
auto hidsysSetHidButtonConfigEmbedded=set,hidsysSetHidButtonConfigLeft=set,hidsysSetHidButtonConfigFull=set;
#include <cassert>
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
    struct {struct {u64 buttons;} state;} entries[16];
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
    auto &bits=data.entries[1].state.buttons;
    auto& left=dev[0].map.hardware_button_capture;
    left=6; // previously mapped to L
    auto& full=dev[2].map.hardware_button_capture;
    auto& builtin=dev[3].map.hardware_button_capture;
    builtin=22; // user already disabled it
    for(auto& device:dev)device.connected=false;
    assert(button.set(true,true) && files.empty());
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
    unsigned mode=1,gap=150;
    auto sample=[&](u64 t,bool held=false,bool shared=false,bool allow=true){
        bits=held?HiddbgNpadButton_Capture:0;
        return button.read(shared,allow,t,fast,mode,gap);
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
    for(int i=0;i<3;i++)assert(!recovery.read(false,true,10000,fast,1,180));
    assert(!recovery.set(true,true) && builtin==21 && left==4 && full==21);
    error=0;
    Button timed{};
    assert(timed.set(true));
    u64 now=11000;
    for(unsigned window:{100u,180u,400u}) {
        auto tick=[&](unsigned dt,bool pressed=false) {
            bits=pressed?HiddbgNpadButton_Capture:0;
            timed.read(false,true,now+=dt,fast,mode,window);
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
    assert(timed.set(false));
    assert(!users && !buffers && !sys && files.empty());
}
''')
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I',source.parent,cpp,'-o',Path(d)/'test'],check=True)
    subprocess.run([Path(d)/'test'],check=True)
print('Capture: refresh contention, cache invalidation, cold boot ownership and handoff, concurrent HOME replay query, single, double, triple, 100/150/180/400 ms boundaries, disabled replay, long holds, release retry, mapping, raw input, hotplug, user edits, write/readback failures, rollback and restart recovery OK')
