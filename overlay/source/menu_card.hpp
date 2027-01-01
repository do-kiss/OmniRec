#pragma once
#include <array>
#include <math.h>
#include <string.h>
#include <memory>
#include <new>
namespace menuCard {
#define OMNI_MENU_CARD
#include "hud/indicator.h"
#undef OMNI_MENU_CARD

// A native-size stopwatch. Supersample the dial, crown and hand at compile
// time so the icon is independent of system font coverage and theme colour.
static void drawStopwatch(tsl::gfx::Renderer *r,int cx,int cy,tsl::Color ink) {
    static constexpr auto mask=[] {
        std::array<uint8_t,18*20> alpha{};
        for(int y=0;y<20;++y) for(int x=0;x<18;++x) {
            unsigned hits=0;
            for(int sy=0;sy<4;++sy) for(int sx=0;sx<4;++sx) {
                const float dx=x+(sx+.5f)/4-9,dy=y+(sy+.5f)/4-11.5f;
                const float d=dx*dx+dy*dy,u=dx-dy,v=dx+dy;
                const bool rim=d>=6.45f*6.45f && d<8.3f*8.3f;
                const bool crown=(dy<-9.6f && dx*dx<9) || (dy<-7 && dx*dx<1);
                const bool button=u>11 && u<14 && v*v<8;
                const bool hand=d<2.1f || (u>=0 && u<6.8f && v*v<1.65f);
                hits+=rim || crown || button || hand;
            }
            alpha[y*18+x]=(hits*15+8)/16;
        }
        return alpha;
    }();
    const auto opacity=ink.a;
    for(int y=0;y<20;++y) for(int x=0;x<18;++x) {
        const unsigned coverage=mask[y*18+x];
        if(!coverage) continue;
        ink.a=(opacity*coverage+7)/15;
        r->setPixelBlendSrc(cx+x-9,cy+y-10,tsl::gfx::Renderer::a(ink));
    }
}

// Same reversible 240 ms transition as the HUD, at the menu's 720p scale.
// Sample one quadrant in place. The timer never allocates a card texture.
struct TimerIcon {
    uint64_t until=0;
    unsigned previous=0,session=0;
    int phase(unsigned state,unsigned shown,uint64_t now) {
        if(session!=shown) { session=shown; previous=0; until=0; }
        const int live=pauseAge(&until,previous,state,now);
        previous=state;
        return live<0?(state==3?PauseMs:0):PauseMs-live;
    }
    static void draw(tsl::gfx::Renderer *r,int cx,int cy,int ms) {
        const auto ink=mixPixel(0xf33f,PauseAmber,ease(float(ms)/float(PauseMs)));
        const float rim=1-ease(ms/80.f),t=ease((ms-80)/160.f);
        const float core=6+2*rim,spread=(8.5f/1.5f)*ease(t),radius=6-4*t;
        const float halfW=6-(4/1.5f)*t,halfH=6+5*t;
        for(int j=0;j<13;++j) for(int i=0;i<13;++i) {
            const float x=i+.5f,y=j+.5f;
            HudPixel p=0;
            if(ms<=80) {
                coverPixel(&p,0xffff,coverage(x,y,core+4*rim)-coverage(x,y,core+2*rim));
                coverPixel(&p,ink,coverage(x,y,core));
            } else {
                const float dx=fabsf(x-spread)-halfW+radius,dy=y-halfH+radius;
                coverPixel(&p,ink,coverage(dx>0?dx:0,dy>0?dy:0,radius));
            }
            if(!(p>>12)) continue;
            const auto color=tsl::gfx::Renderer::a(tsl::Color(p));
            r->setPixelBlendSrc(cx+i,cy+j,color);
            r->setPixelBlendSrc(cx-1-i,cy+j,color);
            r->setPixelBlendSrc(cx+i,cy-1-j,color);
            r->setPixelBlendSrc(cx-1-i,cy-1-j,color);
        }
    }
};

// Reuse the native-size glyphs. Only the home panel has a reduced height.
constexpr int HomeHeight=170,StatusHeight=28;
enum class Panel { Page, Home, HomeWithStatus };
static void draw(tsl::gfx::Renderer *r,int cx,int cy,unsigned scene,unsigned data,
                 int age,int reveal,unsigned transparency,Panel panel=Panel::Page) {
    if(transparency>=100 || (scene>=6 && scene<=8 && reveal>=1800)) return;
    // Frame-local ownership also covers dismissing the overlay mid-animation.
    std::unique_ptr<HudPixel[]> pixels(new(std::nothrow) HudPixel[HudWidth*HudHeight]());
    if(!pixels) return;
    const int reserved=panel==Panel::HomeWithStatus?StatusHeight:0;
    const int half=panel==Panel::Page?int(SaveHalfHeight):(HomeHeight-reserved)/2;
    cy+=reserved/2;
    const int radius=scene>=5 && scene<=8?int(SaveHalfHeight):int(CountRadius);
    drawInsetScene(pixels.get(),scene,data,age,reveal,radius>half?radius-half:0);
    for(int y=128-half;y<128+half;++y) for(int x=152-SaveHalfWidth;x<152+SaveHalfWidth;++x) {
        tsl::Color c(pixels[pixelIndex(x,y)]);
        if(!c.a) continue;
        c.a=(c.a*(100-transparency)+50)/100;
        if(c.a) r->setPixelBlendSrc(cx+x-152,cy+y-128,tsl::gfx::Renderer::a(c));
    }
}
}
