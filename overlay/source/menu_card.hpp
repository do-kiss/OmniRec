#pragma once
#include <math.h>
#include <string.h>
namespace menuCard {
#define OMNI_MENU_CARD
#include "../../launcher/source/indicator.h"
#undef OMNI_MENU_CARD

// Reuse the HUD artwork at native pixel resolution. Only the radius of the
// countdown changes to fit the 205px status area. No extra VI layer.
static void draw(tsl::gfx::Renderer *r,int cx,int cy,unsigned scene,unsigned data,
                 int age,int reveal,unsigned transparency,bool banner=false) {
    static HudPixel pixels[HudWidth*HudHeight];
    memset(pixels,0,sizeof pixels);
    // Reserve the normal status line without scaling the glyphs or clock.
    if(banner) cy+=20;
    drawInsetScene(pixels,scene,data,age,reveal,banner?12:0);
    for(int y=36;y<220;++y) for(int x=32;x<272;++x) {
        tsl::Color c(pixels[pixelIndex(x,y)]);
        if(!c.a) continue;
        c.a=(c.a*(100-transparency)+50)/100;
        if(c.a) r->setPixelBlendSrc(cx+x-152,cy+y-128,tsl::gfx::Renderer::a(c));
    }
}
}
