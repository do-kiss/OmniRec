"""Replay the production fallback worker with a deterministic recorder and clock."""
from pathlib import Path
import subprocess, tempfile

src=Path(__file__).resolve().parents[1]/'stratosphere/sys-omnirec/source'
audio=(src/'applet_mitm_audio.cpp').read_text()
net=(src/'applet_mitm_net.cpp').read_text()
with tempfile.TemporaryDirectory() as tmp:
    test=Path(tmp)/'audio.cpp'
    test.write_text(r'''
#include "audio_fallback.hpp"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <memory>
using u64=uint64_t;
using u32=uint32_t;
using u8=uint8_t;
using namespace omnirec::audio;
std::atomic<u64> audioSession{1},settings{},g_app_tid{2},g_app_pid{9},g_audio_present_pid{9},
    g_app_present_tick{},g_grc_data_ns{},g_audout_ns{},g_rec_sound_ns{},g_audio_state{};
std::atomic<bool> pending{true},active{},g_audio_enabled{true},g_app_excluded{},
    g_ui_session_active{},g_home_running{},g_audio_active{};
''' +net[net.index('u64 GameAudioSession()'):net.index('u32 NetIp()')]+r'''
u64 now=5000*Ms;
u64 armGetSystemTick(){return now;}
u64 armTicksToNs(u64 t){return t;}
int g_game_wake, GameRec, opens, closes, waits, pushes, volumes, scenario;
struct Service{};
struct Event{};
struct Done{};
struct TimeSpan { static int FromMilliSeconds(int ms){return ms;} };
namespace os {
    void WaitEvent(int*){throw Done{};}
    void TimedWaitEvent(int*,int ms){
        if(closes) throw Done{};
        now+=ms*Ms; g_app_present_tick=now;
        assert(now<6000*Ms);
    }
}
bool SwitchUOpen(){return false;}
void LogLine(const char*,...){}
void RecVolume(u64){assert(active && !pending); ++volumes;}
bool RecOpen(Service*,Event*,int,int){
    ++opens;
    if(opens==1) assert(now<=5025*Ms);
    if(scenario==4 && opens==1) return false;
    if(opens==2) assert(now==5125*Ms);
    return true;
}
void RecClose(Service*,Event*){++closes;}
bool R_FAILED(int rc){return rc!=0;}
int eventWait(Event*,int){
    now+=21*Ms; ++waits;
    if(scenario==1 && waits==2){pending=false;active=true;g_audio_active=true;}
    if(scenario==2){pending=false;return 0;}
    if(scenario==3 && waits==2) g_grc_data_ns=now;
    if(scenario==5 && waits==2) g_ui_session_active=true;
    if(waits==4) active=false;
    return 0;
}
u32 Peak(const u8*,size_t){return 1;}
template<class F> bool RecRelease(Service*,int,F fn){
    u64 pcm=1;
    fn(reinterpret_cast<const u8*>(&pcm),sizeof pcm);
    return true;
}
void Push(const u8*,size_t,bool fallback){
    assert(active && !pending && fallback && !g_ui_session_active && !g_grc_data_ns);
    ++pushes;
}
''' +audio[audio.index('        bool GameWanted('):audio.index('        /* ---- v0.7.22: the HOME')]+r'''
int main(){
    settings=8; assert(!GameAudioSession()); settings=0;
    assert(!eligible(now,9,8,now,0,false));
    assert(!eligible(now,9,9,now-500*Ms,0,false));
    assert(!eligible(now,9,9,now,now-159*Ms,false));
    assert(eligible(now,9,9,now,now-160*Ms,false));
    Retry retry;
    assert(retry.ready(1,9,now)); retry.failed(now);
    assert(!retry.ready(1,9,now) && retry.ready(2,9,now));
    retry.failed(now); assert(retry.ready(2,10,now));
    for(scenario=0;scenario<=5;++scenario){
        now=5000*Ms; opens=closes=waits=pushes=volumes=0;
        g_ui_session_active=false; g_grc_data_ns=0;
        pending=scenario==1 || scenario==2;
        active=!pending; g_audio_active=active.load();
        try{ RecThread(nullptr); }catch(Done&){}
        assert(opens==(scenario==4?2:1) && closes==1);
        assert(volumes==(scenario==2?0:1));
        const int expected[]={3,1,0,1,3,1};
        assert(pushes==expected[scenario]);
    }
    puts("Audio: cold start, warm-up, cancel, native recovery, retry and HOME handoff OK");
}
''')
    subprocess.run(['c++','-std=c++20','-I'+str(src),str(test),'-o',tmp+'/check'],check=True)
    subprocess.run([tmp+'/check'],check=True,timeout=5)
