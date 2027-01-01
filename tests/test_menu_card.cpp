#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
// Check that no frame stays allocated between draws, including dismissal.
static unsigned framesAllocated=0;
static bool failAllocation=false;
void *operator new[](size_t n,const std::nothrow_t&) noexcept {
    if(failAllocation) return nullptr;
    assert(n<=152*1024 && !framesAllocated);
    ++framesAllocated;
    return std::malloc(n);
}
void operator delete[](void* p) noexcept {
    assert(framesAllocated==1);
    --framesAllocated;
    std::free(p);
}
void operator delete[](void* p,size_t) noexcept { ::operator delete[](p); }
namespace tsl {
struct Color {
    unsigned a,raw;
    explicit Color(uint16_t packed):a(packed>>12),raw(packed){}
};
namespace gfx {
struct Renderer {
    unsigned pixels=0;
    int minY=0,maxY=205,successTop=205;
    bool icon=false,watch=false;
    unsigned edges=0;
    unsigned center=0,bar=0;
    static Color a(Color c){return c;}
    void setPixelBlendSrc(int x,int y,Color c) {
        assert(x>=0 && x<420 && y>=minY && y<maxY && c.a<=15);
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
#include "../overlay/source/menu_card.hpp"
int main() {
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
