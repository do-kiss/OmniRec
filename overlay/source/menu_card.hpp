#pragma once
#include <math.h>
#include <string.h>
#include <memory>
#include <new>
namespace menuCard {
#define OMNI_MENU_CARD
#include "../../launcher/source/indicator.h"
#undef OMNI_MENU_CARD

// Reuse the HUD artwork at native pixel resolution. Only the radius of the
// countdown changes to fit the 205px status area. No extra VI layer.
static void draw(tsl::gfx::Renderer *r,int cx,int cy,unsigned scene,unsigned data,
                 int age,int reveal,unsigned transparency,bool banner=false) {
    if(transparency>=100 || (scene>=6 && scene<=8 && reveal>=1800)) return;
    // Frame-local ownership also covers dismissing the overlay mid-animation.
    std::unique_ptr<HudPixel[]> pixels(new(std::nothrow) HudPixel[HudWidth*HudHeight]());
    if(!pixels) return;
    // Reserve the normal status line without scaling the glyphs or clock.
    if(banner) cy+=20;
    drawInsetScene(pixels.get(),scene,data,age,reveal,banner?12:0);
    const int half=banner?80:SaveHalfHeight;
    for(int y=128-half;y<128+half;++y) for(int x=152-SaveHalfWidth;x<152+SaveHalfWidth;++x) {
        tsl::Color c(pixels[pixelIndex(x,y)]);
        if(!c.a) continue;
        c.a=(c.a*(100-transparency)+50)/100;
        if(c.a) r->setPixelBlendSrc(cx+x-152,cy+y-128,tsl::gfx::Renderer::a(c));
    }
}
}
