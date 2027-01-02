#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "../overlay/source/heap_buffer.hpp"
// Check that no frame stays allocated between draws, including dismissal.
static unsigned framesAllocated=0;
static bool failAllocation=false;
static void releaseFrame(void* p) noexcept {
    assert(framesAllocated==1);
    --framesAllocated;
    std::free(p);
}
namespace omnirec {
template<class T> auto trackedBuffer(size_t n) {
    assert(n*sizeof(T)<=152*1024 && !framesAllocated);
    auto scratch=tryBuffer<T>(failAllocation?0:n);
    if(scratch) ++framesAllocated;
    return std::unique_ptr<T[],decltype(&releaseFrame)>(scratch.release(),releaseFrame);
}
}
namespace tsl {
struct Color {
    unsigned a,raw;
    explicit Color(uint16_t packed):a(packed>>12),raw(packed){}
};
namespace gfx {
struct Renderer {
    unsigned pixels=0;
    int minY=0,maxY=205,successTop=205;
    bool icon=false,watch=false,cancel=false;
    unsigned edges=0;
    unsigned center=0,bar=0;
    static Color a(Color c){return c;}
    void setPixelBlendSrc(int x,int y,Color c) {
        assert(x>=0 && x<420 && y>=minY && y<maxY && c.a<=15);
        if(cancel) {
            assert(x>=19 && x<37 && y>=58 && y<76 && c.a);
            if(c.a<15) ++edges;
            if(x==28 && y==67) center=c.a;
            if((x==21 || x==34) && (y==60 || y==73)) bar+=c.a;
            if(x==28) {
                assert(y>=63 && y<=70);
                if(y==63 || y==70) assert(c.a<15); // soft edge where the diagonals meet
            }
        }
        if(watch) {
            assert(x>=19 && x<37 && y>=57 && y<77 && c.a);
            if(c.a<15) ++edges;
            if(x==28 && y==57) center=c.a; // crown
            if(x==28 && y==68) bar=c.a;    // hub
        }
        if(icon) {
            assert(x>=15 && x<41 && y>=54 && y<80);
            if(x==28 && y==67) center=c.raw;
            if(x==33 && y==67) bar=c.raw;
        }
        if(c.raw==0xfad6 && y<successTop) successTop=y;
        pixels++;
    }
};
}
}
#define tryBuffer trackedBuffer
#include "../overlay/source/menu_card.hpp"
#undef tryBuffer
static void testPageStatus() {
    using namespace menuCard;
    PageStatus status;
    for(unsigned scene:{0,4,5,6,7,8,10,11,12,13,14,15}) {
        status.update(1|(12<<11),100);
        assert(status.scene==1 && status.seconds==12);
        status.update(scene|(5<<11),110);
        assert(!status.scene && !status.seconds);
    }
    const unsigned preview=2|(((5<<16)|4000)<<11);
    status.update(preview,500);
    assert(!status.scene);
    status.update(0x80000001u|(12<<11),1000);
    status.update(preview,3000);
    assert(status.scene==1 && status.seconds==14);
    status.update(3|(14<<11),3140);
    status.update(preview,4500);
    assert(status.scene==3 && status.seconds==14);
    status.update(1|(15<<11),7800);
    assert(status.scene==1 && status.seconds==15);

    PageMotion motion;
    motion.update(0,1,100);
    motion.update(1,1,120);
    assert(!motion.live && !motion.pause);
    motion.update(1,1,240);
    assert(motion.live==120 && !motion.pause);
    motion.update(1,1,360);
    assert(motion.live==PauseMs && !motion.pause);
    motion.update(3,1,400);
    motion.update(3,1,500);
    assert(motion.live==140 && motion.pause==100);
    motion.update(1,1,500);
    assert(motion.live==140 && motion.pause==100); // no jump on reversal
    motion.update(1,1,600);
    assert(motion.live==PauseMs && !motion.pause);
    motion.update(3,2,610);
    assert(!motion.live && motion.pause==PauseMs); // reopen paused
    motion.update(0,2,650);
    motion.update(0,2,770);
    assert(!motion.live && motion.pause==120);
    motion.update(0,2,890);
    assert(!motion.live && !motion.pause);

    PageLogo idle,dim,bright,repeat,paused,later;
    motion.update(1,3,1000);
    dim.prepare(motion,0);
    bright.prepare(motion,1200);
    repeat.prepare(motion,2400);
    motion.update(3,4,1050);
    paused.prepare(motion,0);
    later.prepare(motion,1200);
    for(unsigned y=0;y<52;++y) for(unsigned x=0;x<52;++x) {
        assert(idle.pixel(x,y)==Icon[y][x]);
        assert(dim.pixel(x,y)==repeat.pixel(x,y));
        assert(paused.pixel(x,y)==later.pixel(x,y));
        assert((paused.pixel(x,y)>>12)==(Icon[y][x]>>12));
        if(x>=15 && x<37 && y>=15 && y<37) {
            assert(dim.pixel(x,y)==Icon[y][x] && bright.pixel(x,y)==Icon[y][x]);
            assert(paused.pixel(x,y)==paused.pixel(51-x,51-y));
        }
    }
    assert(dim.pixel(9,26)!=bright.pixel(9,26) && bright.pixel(9,26)==0xf43f);
    assert(paused.pixel(9,26)==PauseAmber && paused.pixel(26,26)==0xf211);
    assert(paused.pixel(20,26)==PauseAmber && paused.pixel(31,26)==PauseAmber);
    PageLogo transition;
    for(int ms=0;ms<=PauseMs;++ms) {
        motion.pause=ms;
        motion.live=PauseMs-ms;
        transition.prepare(motion,1200);
        for(unsigned y=15;y<37;++y) for(unsigned x=15;x<37;++x) {
            const auto p=transition.pixel(x,y);
            assert((p>>12)==15 && p==transition.pixel(51-x,51-y));
            if(!ms) assert(p==bright.pixel(x,y));
            if(ms==PauseMs) assert(p==paused.pixel(x,y));
        }
        assert(transition.pixel(20,26)!=0xf211); // no blank mid-transition
        if(ms==120) {
            const auto colour=transition.pixel(20,26);
            assert(colour!=0xf43f && colour!=PauseAmber);
        }
    }
    assert(!framesAllocated);
    puts("Subpage clock, preview, logo morph, reversal, reopen and save OK");
}
int main() {
    testPageStatus();
    tsl::gfx::Renderer r;
    {
        using namespace menuCard;
        static HudPixel pixels[HudWidth*HudHeight];
        for(hudSlot=0;hudSlot<6;hudSlot++){
            const auto start=hudPose(4,0),mid=hudPose(4,ArrivalMs/2);
            const auto parked=hudPose(4,ArrivalMs),live=hudPose(1,FlightEnd);
            const auto back=hudPose(ReturnScene,ReturnMs);
            assert(start.y==back.y && start.x==back.x && mid.y!=start.y && mid.y!=parked.y);
            assert(parked.x==live.x && parked.y==live.y && parked.cx==live.cx && parked.cy==live.cy);
            for(int ms=0;ms<=ArrivalMs;ms+=8){
                memset(pixels,0,sizeof pixels);
                drawScene(pixels,4,0,ms,ms);
            }
            auto center=pixelIndex((int)parked.cx,(int)parked.cy);
            assert(pixels[center]==0xffff && !pixels[pixelIndex(210,(int)parked.cy)]);
            drawScene(pixels,1,0,FlightEnd,FlightEnd);
            assert(pixels[center]==0xf33f && pixels[pixelIndex(210,(int)parked.cy)]);
        }
        puts("Six white-dot destinations, waiting and live capsule alignment OK");
    }
    {
        using namespace menuCard;
        tsl::gfx::Renderer cancel;
        cancel.cancel=true;
        drawCancel(&cancel,28,67,tsl::Color(0xf43f));
        assert(!framesAllocated && cancel.center==15 && cancel.bar==4*15 && cancel.edges>16);
        puts("Home cancel: 18x18 bounds, centred cross, four tips and antialiasing OK");
        tsl::gfx::Renderer watch;
        watch.watch=true;
        drawStopwatch(&watch,28,67,tsl::Color(PauseAmber));
        assert(!framesAllocated && watch.center==15 && watch.bar==15);
        assert(watch.edges>20 && watch.pixels<18*20);
        puts("Home stopwatch: 18x20 bounds, aligned centre, crown, hub and antialiasing OK");
        TimerIcon timer;
        assert(timer.phase(1,1,100)==0 && timer.phase(3,1,200)==0);
        assert(timer.phase(3,1,290)==90 && timer.phase(1,1,290)==90);
        assert(timer.phase(1,1,380)==0);
        assert(timer.phase(3,1,500)==0 && timer.phase(3,1,740)==PauseMs);
        assert(timer.phase(1,1,800)==PauseMs && timer.phase(1,1,900)==140);
        assert(timer.phase(3,2,910)==PauseMs); // reopen paused
        assert(timer.phase(0,2,940)==0 && timer.phase(1,2,970)==0);
        for(int ms=0;ms<=PauseMs;++ms) {
            tsl::gfx::Renderer icon;
            icon.icon=true;
            TimerIcon::draw(&icon,28,67,ms);
            assert(!framesAllocated && icon.pixels && icon.pixels<=26*26);
            if(!ms) assert(icon.center==0xf33f);
            if(ms==PauseMs) assert(!icon.center && icon.bar==PauseAmber);
        }
        puts("Timer icon: reversible pause, reopen, bounds and red/amber endpoints OK");
    }
    failAllocation=true;
    menuCard::draw(&r,210,102,5,72,560,0,20);
    assert(!r.pixels && !framesAllocated);
    failAllocation=false;
    for(unsigned n=1;n<=5;n++){
        r.pixels=0;
        menuCard::draw(&r,210,102,10+n,(5<<16)|n*1000,0,0,20);
        assert(r.pixels>20000);
    }
    for(unsigned state=5;state<=8;state++){
        for(int ms=0;ms<=2650;ms+=25) {
            r.pixels=0;
            menuCard::draw(&r,210,102,state,3601,ms,ms>=850?ms-850:0,20);
            if(ms<2300) assert(r.pixels);
            if(ms==2650 && state!=5) assert(!r.pixels);
        }
    }
    r.pixels=0;
    menuCard::draw(&r,210,102,6,3601,1400,550,100);
    assert(!r.pixels);
    for(unsigned lang=0;lang<14;lang++) {
        menuCard::hudLanguage=lang;
        for(unsigned t=0;t<=1250;t+=25) {
            r.pixels=0;
            menuCard::draw(&r,210,102,10,(t/5<<13)|(5<<10)|200,0,0,20);
            if(t<1100) assert(r.pixels>0);
            if(t==1250) assert(!r.pixels);
        }
    }
    r.pixels=0;
    menuCard::draw(&r,210,102,10,(120<<13)|(3<<10)|100,0,0,100);
    assert(!r.pixels);
    using menuCard::Panel;
    constexpr int mid=menuCard::HomeHeight/2;
    r.maxY=menuCard::HomeHeight;
    for(auto panel:{Panel::Home,Panel::HomeWithStatus}) {
        r.minY=panel==Panel::HomeWithStatus?menuCard::StatusHeight:0;
        for(unsigned t=0;t<=1250;t+=10)
            menuCard::draw(&r,210,mid,10,(t/5<<13)|(3<<10)|200,0,0,20,panel);
        for(unsigned n=1;n<=5;n++) {
            r.pixels=0;
            menuCard::draw(&r,210,mid,10+n,(5<<16)|n*1000,0,0,20,panel);
            // A status banner reserves part of the panel. Require the countdown
            // disc to fill the available diameter without clipping its edges.
            const unsigned radius=(r.maxY-r.minY)/2;
            assert(radius>=70 && r.pixels*100>310*radius*radius && r.pixels*100<320*radius*radius);
        }
        r.successTop=r.maxY;
        menuCard::draw(&r,210,mid,6,3601,1400,550,0,panel);
        assert(r.successTop>=r.minY+4 && r.successTop<r.minY+10);
        for(unsigned state=5;state<=8;state++)
            for(int ms=0;ms<=2650;ms+=25)
                menuCard::draw(&r,210,mid,state,3601,ms,ms>=850?ms-850:0,20,panel);
    }
    assert(!framesAllocated);
    puts("Frame scratch released and allocation failure handled OK");
    puts("Home: four standard rows, normal and timed animation bounds OK");
    puts("Inline countdown, spinner, success, failure, no frames, fade and transparency OK");
}
