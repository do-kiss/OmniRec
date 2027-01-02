#include <initializer_list>
#include "countdown.hpp"
#include "feedback_events.hpp"
#include <cassert>
#include <cstdio>
using namespace omnirec::feedback;
struct Device {
    unsigned pulses=0,stops=0,lights=0,kind=0,level=0,loops=0,cleared=0;
    bool on=false,busy=false;
    unsigned peak=0,base=0;
    bool led(Effect e,unsigned n) {
        ++lights;kind=e.light;loops=n;
        auto spec=pattern(e);
        peak=spec.steps[0].level;
        base=spec.base; return true;
    }
    void clear(){ ++cleared;kind=0; }
    void expired(){kind=0;}
    bool pulse(unsigned strength) {
        assert(!on);
        if(busy) return false;
        on=true;level=strength;++pulses;return true;
    }
    void quiet(){assert(on);on=false;++stops;}
};
int main() {
    static_assert(pattern({0,50,Breathe}).ms==2400 && pattern({0,50,Rapid}).ms==1400);
    static_assert(pattern({0,50,Heart}).ms==1200 && pattern({0,50,Twice}).ms==1200);
    for(auto& effect:profile.scenes) assert(!effect.enabled() && effect.strength==70);
    unsigned valid=0;
    for(unsigned brightness=1;brightness<=15;brightness++)
    for(unsigned speed=0;speed<speeds;speed++)
    for(unsigned scene=0;scene<Count;scene++) for(unsigned motor=0;motor<=Triple;motor++)
    for(unsigned light=0;light<=Slow;light++) for(unsigned n=1;n<=5;n++) {
        Effect e{uint8_t(motor),87,uint8_t(light),uint8_t(n)},decoded{};
        if(scene==Countdown) e.cadence=EachSecond;
        e.brightness=brightness;
        e.speed=speed;
        unsigned s=Count;
        assert(decode(request(scene,e),s,decoded)==e.valid(scene));
        if(!e.valid(scene)) continue;
        assert(scene==s && decoded.pack()==e.pack());
        assert(!decode(request(scene,e)|(1ull<<43),s,decoded));
        if(scene==Countdown) assert(duration(e)<=900 && n==1);
        ++valid;
        Player<Device> player;
        auto& d=player.device;
        player.play(e,{},100);
        assert(d.on==bool(motor) && d.kind==light);
        if(motor) assert(d.level==87);
        if(light) {
            assert(d.loops==n && d.peak==brightness);
            assert(d.base==(light==Solid?8:ticks[speed]/(scene==Countdown?2:1)));
            auto standard=e;standard.speed=2;
            assert(pattern(e).ms*pattern(standard).base==pattern(standard).ms*d.base);
            for(unsigned j=0;j<pattern(e).count;j++) assert(pattern(e).steps[j].level<=brightness);
        }
        for(unsigned i=1;i<=duration(e);i++) player.tick(100+i);
        assert(!player.pending() && !d.on && !d.kind);
        assert(d.stops==pulses(motor) && d.stops==d.pulses && d.lights==bool(light));
    }
    assert(valid==965*15*speeds);
    Effect cue{Short,80,Breathe,1,8,0,EachSecond};
    for(unsigned seconds=0;seconds<=5;++seconds) for(auto cadence:{Once,EachSecond}) {
        Timeline<Device> t;
        auto e=cue; e.cadence=cadence;
        const auto end=101+seconds*1000;
        t.begin(e,{},101,end,true);
        for(unsigned now=101;now<=end;++now) {
            const auto wait=t.advance(now,0);
            const auto expected=seconds==0?0:cadence==Once?1:now==end?seconds:1+(now-101)/1000;
            assert(t.device.lights==expected && t.device.pulses==expected);
            if(now<end) assert(wait<=1000-(now-101)%1000);
        }
        assert(!t.pending());
    }
    Timeline<Device> t;
    omnirec::CountdownClock clock;
    clock.start(3100);
    t.begin(cue,{},100,3100);
    clock.press(clock.Menu,400);
    for(unsigned now=401;now<=1700;++now) t.advance(now,clock.until(now));
    assert(t.device.lights==1);
    clock.release(clock.Menu,1700);
    assert(t.advance(1899,clock.until(1899))==1);
    t.advance(1900,clock.until(1900));
    assert(t.device.lights==2 && t.device.on);
    t.begin(cue,{},1901,4901,true);
    assert(t.device.pulses==3 && t.device.on);
    t.advance(4000,0);
    assert(t.digit==1 && t.device.pulses==4);
    t.begin({Short,90,Single},{},4001);
    assert(t.device.on && t.device.level==90 && t.device.kind==Single && !t.digit);
    t.advance(6000,0);
    assert(!t.pending() && !t.device.on);
    t.begin(cue,{Silent,50,Solid},6001,7001,true);
    t.advance(7001,0);
    assert(t.device.kind==Solid && !t.device.on && !t.digit);
    t.reset(7002);
    preview(cue,5,100);
    assert(previewDeadline()==5100 && previewRing(100)==((5u<<16)|5000));
    assert(previewRing(1100)==((5u<<16)|4000) && !previewRing(5100));
    preview(cue,3,1200);
    assert(previewDeadline()==4200 && previewRing(1200)==((3u<<16)|3000));
    notify(Cancel);
    auto latest=event.load();
    assert(!previewRing(1201));
    endPreview(1201);
    assert(latest && event.exchange(0)==latest && !previewing);
    // A motor-only start and an early light expiry both wait for pulse 3.
    for(auto lamp:{Dark,Single}) {
        Timeline<Device> start;
        start.begin({Triple,80,uint8_t(lamp),1,10,4},{Silent,50,Breathe},100);
        for(unsigned now=101;now<595;++now) {
            start.advance(now,0);
            assert(start.device.kind!=Breathe);
        }
        start.advance(595,0);
        assert(start.device.kind==Breathe && !start.device.on && start.device.pulses==3);
        start.begin({}, {},596);
        assert(!start.pending() && !start.device.kind);
    }
    Timeline<Device> single;
    auto once=cue; once.cadence=Once;
    single.begin(once,{},100,5100);
    single.advance(165,5100);
    single.advance(1000,5100);
    assert(!single.pending() && single.device.pulses==1 && single.device.lights==1);
    Player<Device> p;
    auto& d=p.device;
    profile.scenes[Start]={Triple,10,Single,2,15,4};
    profile.scenes[Running]={Silent,50,Breathe,1,3,0};
    notify(Start);
    auto cmd=event.exchange(0);
    p.play(Effect::unpack(uint32_t(cmd)),Effect::unpack(cmd>>32),1);
    assert(d.kind==Single && d.peak==15 && d.base==4 && d.on && d.level==10);
    p.tick(66);p.tick(216);p.tick(281);p.tick(431);p.tick(496);
    assert(!d.on && d.pulses==3);
    p.tick(800); assert(d.kind==Single);
    p.tick(801); assert(d.kind==Breathe && d.loops==0 && d.peak==3 && d.base==12);
    p.tick(11600);assert(d.lights==2);
    p.tick(11601);assert(d.lights==3);
    p.play({Long,90,Heart,1},{},11602);
    assert(d.on && d.kind==Heart && d.cleared==1);
    p.stop(11603);
    p.play({Short,100,Dark,1},{},11604);
    p.tick(11952); assert(!d.on);
    p.tick(11953); assert(d.on);
    p.tick(12018); assert(!d.on);
    p.tick(50000);
    assert(!d.on && !d.kind && !p.pending());
    d.busy=true;
    p.play({Short,75,Single,1},{},50001);
    assert(!d.on && d.kind==Single);
    p.stop(50002);
    puts("Controller: 72375 scene/effect/brightness/speed combinations, IPC, combined preview, transition, renewal, interruption and busy motor OK");
}
