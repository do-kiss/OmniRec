#pragma once
#include <array>
#include "icon.hpp"
#include <math.h>
#include <string.h>
#include "heap_buffer.hpp"
namespace menuCard {
#define OMNI_MENU_CARD
#include "hud/indicator.h"
#undef OMNI_MENU_CARD

// Subpages share the recorder clock. Scene 2 temporarily borrows the menu
// packet for a Y countdown preview, but does not change the recording state.
struct PageStatus {
    unsigned scene=0,seconds=0;
    uint64_t tick=0;
    void update(unsigned packet,uint64_t now) {
        const auto next=packet&15;
        if(next==2) {
            if(scene==1 && now>=tick+1000) {
                const unsigned delta=(now-tick)/1000;
                seconds+=delta;
                tick+=delta*1000;
            }
            return;
        }
        if(next!=1 && next!=3) { *this={}; return; }
        const auto elapsed=(packet>>11)&0xfffff;
        if(scene!=next || elapsed!=seconds) tick=now;
        scene=next;
        seconds=elapsed;
    }
};

// Track breathing and the pause shape independently. A reversal starts
// at the current pose, even if a save interrupts the transition.
struct PageMotion {
    uint64_t tick=0;
    unsigned session=0,previous=0;
    int live=0,pause=0;
    void update(unsigned scene,unsigned shown,uint64_t now) {
        const bool reset=!tick || session!=shown || now-tick>=PauseMs;
        const int step=reset?PauseMs:int(now-tick);
        const auto advance=[&](int phase,unsigned target) {
            const int next=phase+((reset?scene:previous)==target?step:-step);
            return next<0?0:next>PauseMs?PauseMs:next;
        };
        live=advance(live,1);
        pause=advance(pause,3);
        previous=scene;
        tick=now;
        session=shown;
    }
};

// Preserve the original broken ring. Only the changing centre needs
// subpixel samples, and each quadrant mirrors the same 11 x 11 pixels.
struct PageLogo {
    int live=0,pause=0;
    float amber=0;
    uint16_t ink[16],centre[11][11];
    void prepare(const PageMotion &motion,uint64_t now) {
        live=motion.live;
        pause=motion.pause;
        amber=ease(float(pause)/float(PauseMs));
        if(!live && !pause) return;
        const auto tint=mixPixel(0xf43f,PauseAmber,amber);
        const unsigned phase=now%2400;
        const float pulse=ease((phase<1200?phase:2400-phase)/1200.f);
        const float strength=1.f-.58f*ease(float(live)/float(PauseMs))*(1.f-pulse);
        // The logo's red channel encodes coverage from 1 (tile) to 15 (ink).
        for(unsigned i=2;i<=15;i++)
            ink[i]=mixPixel(0xf211,tint,strength*(i-1)/14.f);
        if(!pause || pause==PauseMs) return;
        // Two coincident discs narrow into rounded bars as their centres
        // move apart. Sample their union so there is no seam at the midpoint.
        const float t=amber,shrink=(1-t)*(1-t);
        const float radius=2+8.4f*shrink,halfW=3+7.4f*shrink,halfH=10.4f-.4f*t;
        for(int j=0;j<11;j++) for(int i=0;i<11;i++) {
            const float dx=fabsf(i+.5f-5*t)-halfW+radius,dy=j+.5f-halfH+radius;
            centre[j][i]=mixPixel(0xf211,tint,coverage(dx>0?dx:0,dy>0?dy:0,radius));
        }
    }
    uint16_t pixel(unsigned x,unsigned y) const {
        const auto original=Icon[y][x];
        if(!live && !pause) return original;
        const unsigned i=x<26?25-x:x-26,j=y<26?25-y:y-26;
        if(i>10 || j>10) return (original&15)>1?ink[original&15]:original;
        if(!pause) return original;
        if(pause<PauseMs) return centre[j][i];
        // Two 6 x 20 bars with a four-pixel gap and soft, rounded ends.
        if(i<2 || i>=8 || j>=10) return 0xf211;
        const unsigned edge=(i<5?i-2:7-i)+(9-j);
        return ink[edge==0?6:edge==1?14:15];
    }
};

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

// Rounded cross in the same 18 px slot as the record dot. Store just one
// quadrant, with the stroke coverage sampled at compile time.
static void drawCancel(tsl::gfx::Renderer *r,int cx,int cy,tsl::Color ink) {
    static constexpr auto mask=[] {
        std::array<uint8_t,9*9> alpha{};
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) {
            unsigned hits=0;
            for(int sy=0;sy<4;++sy) for(int sx=0;sx<4;++sx) {
                const float u=x+(sx+.5f)/4,v=y+(sy+.5f)/4;
                const float p=u+v<13?(u+v)/2:6.5f;
                hits+=(u-p)*(u-p)+(v-p)*(v-p)<=4.f;
            }
            alpha[y*9+x]=(hits*15+8)/16;
        }
        return alpha;
    }();
    const auto opacity=ink.a;
    for(int y=0;y<9;++y) for(int x=0;x<9;++x) {
        const unsigned coverage=mask[y*9+x];
        if(!coverage) continue;
        ink.a=(opacity*coverage+7)/15;
        const auto color=tsl::gfx::Renderer::a(ink);
        r->setPixelBlendSrc(cx+x,cy+y,color);
        r->setPixelBlendSrc(cx-1-x,cy+y,color);
        r->setPixelBlendSrc(cx+x,cy-1-y,color);
        r->setPixelBlendSrc(cx-1-x,cy-1-y,color);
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
    auto pixels=omnirec::tryBuffer<HudPixel>(HudWidth*HudHeight);
    if(!pixels) return;
    std::memset(pixels.get(),0,sizeof(HudPixel)*HudWidth*HudHeight);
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
