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
    unsigned a;
    explicit Color(uint16_t packed):a(packed>>12){}
};
namespace gfx {
struct Renderer {
    unsigned pixels=0;
    int minY=0;
    static Color a(Color c){return c;}
    void setPixelBlendSrc(int x,int y,Color c) {
        assert(x>=0 && x<420 && y>=minY && y<205 && c.a<=15);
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
    r.minY=40;
    for(unsigned t=0;t<=1250;t+=10)
        menuCard::draw(&r,210,102,10,(t/5<<13)|(3<<10)|200,0,0,20,true);
    for(unsigned n=1;n<=5;n++)
        menuCard::draw(&r,210,102,10+n,(5<<16)|n*1000,0,0,20,true);
    for(unsigned state=5;state<=8;state++)
        for(int ms=0;ms<=2650;ms+=25)
            menuCard::draw(&r,210,102,state,3601,ms,ms>=850?ms-850:0,20,true);
    assert(!framesAllocated);
    puts("Frame scratch released and allocation failure handled OK");
    puts("Top 40 px reserved for status during countdown and saving OK");
    puts("Inline countdown, spinner, success, failure, no frames, fade and transparency OK");
}
