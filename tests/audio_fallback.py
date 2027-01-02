"""Replay the production fallback worker with a deterministic recorder and clock."""
from pathlib import Path
import subprocess, tempfile

src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
audio=(src/'audio.cpp').read_text()
net=(src/'recording_output.cpp').read_text()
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
std::atomic<bool> pending{true},active{},suspended{},g_audio_enabled{true},g_app_excluded{},
    g_ui_session_active{},g_home_running{},g_audio_active{};
''' +net[net.index('bool NetClientPresent()'):net.index('u32 NetIp()')]+r'''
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
std::atomic<u64> g_live_pid{},g_applet_target_pid{};
''' +audio[audio.index('        u64 AlbumAudioPid()'):audio.index('        constinit std::atomic<u64> g_rec_sound_ns')]+r'''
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
    g_applet_target_pid=44; g_live_pid=44; g_app_present_tick=now;
    assert(AlbumAudioPid()==44 && !GameWanted(1,9));
    g_live_pid=9; assert(!AlbumAudioPid() && GameWanted(1,9));
    g_live_pid=0; g_applet_target_pid=0; g_app_present_tick=0;
    settings=8; assert(!GameAudioSession()); settings=0;
    assert(!eligible(now,9,8,now,0,false));
    assert(!eligible(now,9,9,now-500*Ms,0,false));
    assert(!eligible(now,9,9,now,now-159*Ms,false));
    assert(eligible(now,9,9,now,now-160*Ms,false));
    static_assert(retryMs(1)==100 && retryMs(2)==300 && retryMs(4)==2500 && retryMs(1000)==5000);
    InputHealth mix;
    mix.observe(now,3840,true);
    for(unsigned i=1;i<=17;++i) mix.observe(now+i*20*Ms,3840,false);
    assert(mix.prefer(now+340*Ms) && !mix.quietRuns);
    mix.observe(now+360*Ms,3840,false);
    assert(!mix.prefer(now+360*Ms) && mix.quietRuns==1 && !mix.returns);
    mix.observe(now+380*Ms,3840,true);
    assert(mix.prefer(now+380*Ms) && mix.returns==1 && mix.longest==17280);
    mix.observe(now+700*Ms,3840,false);
    assert(mix.quiet==960 && mix.quietRuns==1);
    SilenceProbe gate;
    for(unsigned ms=0; ms<=360; ms+=20) assert(gate.primary(now+ms*Ms,false));
    assert(gate.probing && !gate.fallback(now+361*Ms,false));
    assert(gate.fallback(now+362*Ms,true));
    assert(!gate.primary(now+380*Ms,false));
    assert(gate.primary(now+400*Ms,true) && !gate.fallback(now+401*Ms,true));
    assert(!gate.probing && gate.fallback(now+600*Ms,true));
    static_assert(pcmEndUs(500000,19200)==400000 && pcmEndUs(500000,0)==500000);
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
    subprocess.run(['c++','-std=c++20','-I',Path(__file__).resolve().parents[1]/'common','-I'+str(src),str(test),'-o',tmp+'/check'],check=True)
    subprocess.run([tmp+'/check'],check=True,timeout=5)
