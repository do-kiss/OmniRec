#pragma once
#include <stdint.h>
#include <math.h>
#include <string.h>
#include "indicator_font.h"
#include "hud_labels.h"
static unsigned hudLanguage=0;

// VI positions use a 1920x1080 canvas. Keep the layer and its backing
// texture 1:1. The banner at 720p is 194x50 with 20px top/right margins.
enum { HudWidth=304, HudHeight=256, BannerWidth=291, BannerHeight=75 };
// The HUD process has one layer. Bottom slots move the local art as well
// as the layer, keeping the entire 304x256 surface inside the display.
#ifdef OMNI_MENU_CARD
typedef uint16_t HudPixel;
enum { CountRadius=89 };
#else
typedef uint32_t HudPixel;
enum { CountRadius=111 };
#endif
static unsigned hudSlot=2;
static int bannerY(void) { return hudSlot>=3?HudHeight-BannerHeight:0; }
static inline unsigned pixelIndex(unsigned x,unsigned y) {
    // RGBA8888: 16 pixels per GOB row, 16 GOBs per block column.
    return (y/128)*HudWidth*128+(x/16)*2048+((y%128)/8)*128+
           ((x%16)/8)*64+((y%8)/2)*16+((x%8)/4)*8+(y%2)*4+x%4;
}
// Blend a coverage sample against the panel before applying global opacity.
// In particular, the edge of the red core must not punch holes in the panel.
static unsigned mixPixel(unsigned a,unsigned b,float t) {
    if(t<=0) return a;
    if(t>=1) return b;
    unsigned p=0;
    for(int n=0;n<16;n+=4) {
        int av=(a>>n)&15,bv=(b>>n)&15;
        p|=(unsigned)(av+(bv-av)*t+.5f)<<n;
    }
    return p;
}
// Only boundary pixels need subpixel samples. The 4x4 grid gives one
// coverage step per available alpha level without a second framebuffer.
static float coverage(float x,float y,float r) {
    const float d=x*x+y*y;
    if(d<=(r-.71f)*(r-.71f) && r>=.71f) return 1;
    if(d>=(r+.71f)*(r+.71f)) return 0;
    int n=0;
    for(int j=-3;j<=3;j+=2) for(int i=-3;i<=3;i+=2) {
        float dx=x+i*.125f,dy=y+j*.125f;
        n+=dx*dx+dy*dy<=r*r;
    }
    return n/16.f;
}
static void coverPixel(HudPixel *p,unsigned color,float amount) {
    if(amount<=0) return;
    if(amount>=1) *p=color;
    else if(*p>>12) *p=mixPixel(*p,color,amount);
    else *p=(color&4095)|((unsigned)((color>>12)*amount+.5f)<<12);
}
static void rounded(HudPixel *buf,int x,int y,int w,int h,int r,unsigned color) {
    for(int j=0;j<h;j++) for(int i=0;i<w;i++) {
        float a=i<r?r-i-.5f:i>=w-r?i-w+r+.5f:0;
        float b=j<r?r-j-.5f:j>=h-r?j-h+r+.5f:0;
        coverPixel(&buf[pixelIndex(x+i,y+j)],color,a && b?coverage(a,b,r):1);
    }
}
static void glyphAt(HudPixel *buf,int x,int y,const uint32_t *span,unsigned color) {
    while(*span) {
        uint32_t v=*span++;
        unsigned row=y+(v>>22),left=x+((v>>13)&511),len=(v>>4)&511;
        unsigned a=v&15;
        // Composite the antialiased glyph over the translucent black panel.
        for(unsigned i=0;i<len;i++) {
            HudPixel *p=&buf[pixelIndex(left+i,row)];
            const unsigned back=*p,remain=((back>>12)*(15-a)+7)/15;
            const unsigned alpha=a+remain;
            unsigned pixel=alpha<<12;
            for(int shift=0;shift<12;shift+=4)
                pixel|=((((color>>shift)&15)*a+((back>>shift)&15)*remain+alpha/2)/alpha)<<shift;
            *p=pixel;
        }
    }
}
// Keep the label and timer fixed when switching between live and paused.
static void capsuleText(HudPixel *buf,unsigned data,unsigned accent) {
    glyphAt(buf,HudWidth-BannerWidth+66,bannerY()+22,recMask[0],accent);
    unsigned sec=data%60,min=data/60%60,hr=data/3600%100;
    unsigned digits[]={hr/10,hr%10,10,min/10,min%10,10,sec/10,sec%10};
    int hours=data>=3600;
    int stride=hours?20:25;
    int colon=hours?9:10;
    int pos=HudWidth-BannerWidth+(hours?143:157);
    int center=37+bannerY();
    for(int i=hours?0:3;i<8;i++) {
        if(digits[i]==10) {
            int r=2;
            for(int s=-1;s<=1;s+=2) rounded(buf,pos+colon/2-r,center+s*(7)-r,2*r,2*r,r,0xffff);
            pos+=colon;
        } else {
            int w=hours?18:20;
            const uint32_t *span=(hours?compactMask:digitMask)[digits[i]];
            glyphAt(buf,pos+(stride-w)/2,center-w*3/4,span,0xfff);
            pos+=stride;
        }
    }
}
static int smooth(int ms,int length) {
    if(ms<=0) return 0;
    if(ms>=length) return 256;
    int t=ms*256/length;
    return t*t*(768-2*t)/65536;
}
static void stroke(HudPixel *buf,int x,int y,int dx,int dy,int progress,unsigned color) {
    // Distance to a segment with round caps. Fractional endpoints avoid
    // snapping the check mark to integer points as it grows.
    float vx=dx*progress/256.f,vy=dy*progress/256.f;
    float length2=vx*vx+vy*vy;
    for(int j=y+(dy<0?dy:0)-4;j<=y+(dy>0?dy:0)+4;j++)
        for(int i=x+(dx<0?dx:0)-4;i<=x+(dx>0?dx:0)+4;i++) {
            float px=i+.5f-x,py=j+.5f-y;
            float t=length2?(px*vx+py*vy)/length2:0;
            t=t<0?0:t>1?1:t;
            float ex=px-t*vx,ey=py-t*vy;
            coverPixel(&buf[pixelIndex(i,j)],color,3.5f-sqrtf(ex*ex+ey*ey));
        }
}
static void pip(HudPixel *buf,float cx,float cy,float radius,float gap,float band,unsigned color) {
    float outer=radius+gap+band;
    for(int j=(int)(cy-outer-1);j<=cy+outer+1;j++)
        for(int i=(int)(cx-outer-1);i<=cx+outer+1;i++) {
            float x=i+.5f-cx,y=j+.5f-cy;
            HudPixel *p=&buf[pixelIndex(i,j)];
            if(band>0) {
                float rim=coverage(x,y,outer)-coverage(x,y,radius+gap);
                coverPixel(p,0xffff,rim);
            }
            coverPixel(p,color,coverage(x,y,radius));
        }
}
static float ease(float t);
static const unsigned char *localizedLabel(unsigned index) {
    const unsigned lang=hudLanguage<sizeof(hudLabels)/sizeof(*hudLabels)?hudLanguage:0;
    return hudLabels[lang][index];
}
static void drawLabel(HudPixel *buf,const unsigned char *run,int cy,int labelShift,unsigned ink,float opacity) {
    const int labelWidth=*run++,labelHeight=*run++;
    for(int y=0;y<labelHeight;++y) {
        for(int x=0;x<labelWidth;) {
            const unsigned value=*run++;
            const int length=(value>>4)+1;
            if(value&15) for(int j=0;j<length;++j) {
                HudPixel *pixel=&buf[pixelIndex(152+labelShift-labelWidth/2+x+j,cy-labelHeight/2+y)];
                *pixel=mixPixel(*pixel,ink,opacity*(value&15)/15.f);
            }
            x+=length;
        }
    }
}
static void elapsedText(HudPixel *buf,unsigned seconds,int cy,float opacity) {
    unsigned hr=seconds/3600%100,min=seconds/60%60,sec=seconds%60;
    unsigned digits[]={hr/10,hr%10,10,min/10,min%10,10,sec/10,sec%10};
    int x=152-98;
    for(int i=0;i<8;i++) {
        if(digits[i]==10) {
            for(int sign=-1;sign<=1;sign+=2)
                rounded(buf,x+4,cy+sign*8-3,6,6,3,mixPixel(0xf211,0xffff,opacity));
            x+=14;
        } else {
            drawLabel(buf,elapsedMask[digits[i]],cy,x+14-152,0xffff,opacity);
            x+=28;
        }
    }
}
#ifdef OMNI_MENU_CARD
enum { SaveHalfHeight=100 };
#else
enum { SaveHalfHeight=105 };
#endif
// SaveFromPause is local to the renderer. The launcher has already stripped
// the return-flight flag from the 20-bit duration field.
enum { SaveHalfWidth=134, SaveFromPause=1u<<21, PauseAmber=0xf3bf };
static void saveCard(HudPixel *buf,unsigned state,unsigned seconds,int age,int reveal,int inset) {
    const int ok=state==6;
    const float grow=ease(age/335.f);
    const float rise=ease((age-70)/290.f);
    // The returned disc expands in place. The white rim becomes a spinner.
    const int half=SaveHalfHeight-inset;
    const int compact=half<=80;
    const int w=32+(int)((SaveHalfWidth-32)*grow+.5f),h=32+(int)((half-32)*grow+.5f);
    rounded(buf,152-w,128-h,2*w,2*h,32-(int)(10*grow),mixPixel(0xe211,0xf211,grow));
    // Leave space above the spinner in the shorter home panel.
    const int center=compact?87:(inset?82:78);
    const float cy=128+(center-128)*rise,rad=22+(compact?1:9)*grow;
    const float dissolve=ease(age/205.f);
    if(dissolve<1) pip(buf,152,cy,15*(1-dissolve),0,0,(seconds&SaveFromPause)?PauseAmber:0xf33f);
    seconds&=~SaveFromPause;
    const unsigned accent=state==5?mixPixel(0xffff,0xffdb,grow):ok?0xfad6:0xf33f;
    float phase=age%800*0.00785398163f;
    float gap=1.885f*grow*(state==5?1:1-ease(reveal/180.f));
    float dx=cosf(phase),dy=sinf(phase);
    float cutoff=cosf(gap*.5f);
    float width=2+grow;
    for(int j=(int)(cy-rad-6);j<=cy+rad+6;j++) for(int i=116;i<188;i++) {
        float x=i+.5f-152,y=j+.5f-cy;
        float dist=sqrtf(x*x+y*y);
        if(fabsf(dist-rad)>width+.71f) continue;
        float cov=coverage(x,y,rad+width)-coverage(x,y,rad-width);
        if(cov<=0) continue;
        float edge=dist*cutoff-(x*dx+y*dy);
        unsigned c=gap>.01f?mixPixel(0xd655,accent,edge/(sinf(gap*.5f)+.01f)+.5f):accent;
        HudPixel *p=&buf[pixelIndex(i,j)];
        *p=mixPixel(*p,c,cov);
    }
    if(ok && reveal>110) {
        stroke(buf,138,center,10,10,smooth(reveal-110,120),accent);
        if(reveal>230) stroke(buf,148,center+10,19,-21,smooth(reveal-230,180),accent);
    } else if(state>=7) {
        stroke(buf,143,center-9,18,18,smooth(reveal,200),accent);
        stroke(buf,161,center-9,-18,18,smooth(reveal,200),accent);
    }
    if(age<250) return;
    const unsigned ink=state<=6?0xffff:accent;
    const int labelShift=state>=7 && reveal<360?(int)(7.f*(1-reveal/360.f)*sinf(reveal*.07f)):0;
    const float opacity=ease((age-250)/190.f);
    drawLabel(buf,localizedLabel(state-5),compact?134:140,labelShift,ink,opacity);
    elapsedText(buf,seconds,compact?177:187,opacity);
    if(state!=5 && reveal>1530) {
        int fade=smooth(1800-reveal,270);
        for(int j=128-half;j<128+half;j++) for(int i=152-w;i<152+w;i++) {
            HudPixel *p=&buf[pixelIndex(i,j)];
            *p=(*p&4095)|(((*p>>12)*fade/256)<<12);
        }
    }
}
// Geometry in physical VI coordinates. The layer and its local artwork move
// together; no full-screen allocation is needed to cover the flight path.
enum { ArrivalMs=520, ExpandStart=ArrivalMs+75, ExpandMs=320,
       FlightEnd=ExpandStart+ExpandMs, ReturnScene=9, ReturnMs=ArrivalMs+ExpandMs };
// Flight and expansion run on separate clocks. If the encoder is late,
// stay at the destination until the first frame, then start opening at zero.
typedef struct {
    uint64_t flyAt,openAt;
    int armed,flying,opening,parked,reverseOffset;
} HudTransition;
static inline int outwardAge(HudTransition *m,unsigned live,uint64_t now) {
    // Reopening a live HUD does not replay the entrance. If no countdown
    // was visible and we are still waiting, resume at the parked position.
    if(!m->armed && live) return FlightEnd;
    if(!m->armed) m->armed=m->parked=1;
    if(!m->parked) {
        if(!m->flying) { m->flying=1; m->flyAt=now; }
        uint64_t travel=now-m->flyAt;
        if(travel<ArrivalMs) return (int)travel;
    }
    if(!live) return ArrivalMs;
    if(!m->opening) { m->opening=1; m->openAt=now; }
    uint64_t opening=now-m->openAt;
    return opening>=ExpandMs?FlightEnd:ExpandStart+(int)opening;
}
typedef struct { int x,y; float cx,cy; } HudPose;
static float ease(float t) {
    return t<=0?0:t>=1?1:t*t*(3.f-2.f*t);
}
static HudPose hudPose(unsigned state,int flight) {
    if(state==3) { state=1; flight=FlightEnd; }
    if(state==ReturnScene) { state=1; flight=FlightEnd-flight; }
    // Preserve the reverse path's end point. Only the outward white dot
    // starts moving without the old 75 ms delay.
    const int offset=state==4?0:FlightEnd-ReturnMs;
    float t=(state==1 || state==4)?ease((flight-offset)/(float)ArrivalMs):0;
    float u=t*(.65f+.35f*t),v=t*(1.57f-.57f*t);
    const int targetX[3]={17,802,1586};
    int dy=hudSlot>=3?1:-1;
    float x=808+(targetX[hudSlot%3]-808)*u;
    if(hudSlot%3==1) x+=250*t*(1-t);
    return (HudPose){(int)(x+.5f),412+dy*(int)(382*v+.5f),
                     152-101.5f*u,128+dy*90.5f*v};
}
// Analytic edge coverage on straight segments and both circular end caps.
static void pill(HudPixel *buf,float x,float y,float r,float length,unsigned color) {
    int left=(int)(x-r),right=(int)(x+r+length);
    int top=(int)(y-r),bottom=(int)(y+r);
    for(int j=top<0?0:top;j<=bottom && j<HudHeight;j++) {
        float dy=j+.5f-y;
        for(int i=left<0?0:left;i<=right && i<HudWidth;i++) {
            float dx=i+.5f-x;
            dx=dx<0?dx:dx>length?dx-length:0;
            coverPixel(&buf[pixelIndex(i,j)],color,coverage(dx,dy,r));
        }
    }
}
static void arc(HudPixel *buf,float cx,float cy,float radius,float remaining) {
    const float angle=6.283185307f*remaining;
    const float ex=sinf(angle),ey=-cosf(angle),r=radius-9.f;
    // Only sample the narrow annulus. A half-plane test avoids per-pixel atan2.
    for(int j=(int)(cy-r-7);j<=cy+r+7;j++) {
        const float dy=j+.5f-cy,outer=(r+6)*(r+6)-dy*dy;
        if(outer<=0) continue;
        float inner=(r-6)*(r-6)-dy*dy;
        int hi=(int)(sqrtf(outer)+1),lo=inner<=0?0:(int)sqrtf(inner);
        for(int k=lo;k<=hi;k++) for(int s=-1;s<=1;s+=2) {
            int i=(int)cx+(s<0?-k-1:k);
            float dx=i+.5f-cx;
            float d=fabsf(sqrtf(dx*dx+dy*dy)-r);
            if(d>3.5f) continue;
            int before=dx*ey-dy*ex>=0;
            int lit=remaining>.5f?(dx>=0 || before):(dx>=0 && before);
            unsigned c=lit && remaining>0?0xf65f:0xd544;
            if(d>2.5f) {
                unsigned mixed=0,weight=(unsigned)((3.5f-d)*16);
                for(int b=0;b<16;b+=4)
                    mixed|=((((c>>b)&15)*weight+((0xd211>>b)&15)*(16-weight))>>4)<<b;
                c=mixed;
            }
            buf[pixelIndex(i,j)]=c;
        }
    }
    if(remaining>0) {
        pill(buf,cx,cy-r,3,0,0xf65f);
        pill(buf,cx+ex*r,cy+ey*r,3,0,0xf65f);
    }
}
enum { PauseMs=240, PauseFrameMs=30 };
// Only animate an edge between two visible timers. Reopening the layer in
// either state immediately paints that state. A reversal retraces the same curve.
// The return value is the live portion of the transition, or -1 when idle.
static inline int pauseAge(uint64_t *until,unsigned last,unsigned state,uint64_t now) {
    if((last==1 && state==3) || (last==3 && state==1)) {
        const uint64_t left=*until>now?*until-now:0;
        *until=now+PauseMs-left;
    } else if(state!=1 && state!=3) *until=0;
    if(!*until) return -1;
    const int remaining=*until>now?(int)(*until-now):0;
    if(!remaining) *until=0;
    return state==3?remaining:PauseMs-remaining;
}
// Two identical rounded bars initially occupy the same disc. Sample their
// union once to keep the seam clean as they stretch and separate.
static void pauseBars(HudPixel *buf,float cx,float cy,float t,unsigned ink) {
    const float halfW=9-4*t,halfH=9+7.5f*t,r=9-6*t;
    const float spread=8.5f*ease(t);
    for(int j=(int)cy-17;j<=(int)cy+17;j++) {
        float y=fabsf(j+.5f-cy)-halfH+r;
        if(y<0) y=0;
        for(int i=(int)cx-15;i<=(int)cx+15;i++) {
            float x=fabsf(fabsf(i+.5f-cx)-spread)-halfW+r;
            if(x<0) x=0;
            coverPixel(&buf[pixelIndex(i,j)],ink,coverage(x,y,r));
        }
    }
}
static void capsuleFrame(HudPixel *buf,unsigned data,int flight,int collapse,int waiting,
                         int pauseMs,int amberReturn) {
    HudPose p=hudPose(waiting?4:1,flight);
    float shrink=ease(collapse/265.f),open=waiting?0:ease((flight-ExpandStart)/215.f);
    float radius=111-79*shrink+5.5f*open;
    pill(buf,p.cx,p.cy,radius,216*open,0xe211);
    if(shrink<.88f) arc(buf,p.cx,p.cy,radius,0);
    float dot=ease(collapse/145.f);
    // At rest the red radius, gap and rim are 8, 2 and 2 pixels on a
    // 720p panel. All contours share one physical centre and a single sample.
    const float tint=amberReturn?1:ease((float)pauseMs/(float)PauseMs);
    const unsigned ink=mixPixel(0xf33f,PauseAmber,tint);
    if(pauseMs>80) {
        pauseBars(buf,p.cx,p.cy,ease((pauseMs-80)/160.f),ink);
    } else if(dot>0) {
        // First draw the white ring inwards, then let the disc divide.
        const float shrinkRim=ease(pauseMs/80.f);
        const float core=15-3*open;
        pip(buf,p.cx,p.cy,(core+(9-core)*shrinkRim)*dot,(5-2*open)*dot*(1-shrinkRim),
            (4-open)*dot*(1-shrinkRim),waiting?0xffff:amberReturn?ink:
            mixPixel(0xffff,ink,ease((flight-ExpandStart)/175.f)));
    }
    if(waiting || flight<=ExpandStart+205) return;
    capsuleText(buf,data,mixPixel(0x66f,PauseAmber,tint));
    if(flight<FlightEnd) {
        const int x=HudWidth-BannerWidth;
        int a=smooth(flight-ExpandStart-205,ExpandMs-205);
        for(int j=bannerY()+20;j<bannerY()+55;j++) for(int i=x+55;i<HudWidth-10;i++) {
            HudPixel *pixel=&buf[pixelIndex(i,j)];
            unsigned c=*pixel;
            if(c==0xe211) continue;
            unsigned mixed=0;
            for(int b=0;b<16;b+=4)
                mixed|=((((c>>b)&15)*a+((0xe211>>b)&15)*(256-a))>>8)<<b;
            *pixel=mixed;
        }
    }
}
static inline void capsule(HudPixel *buf,unsigned data,int flight,int collapse,int waiting) {
    capsuleFrame(buf,data,flight,collapse,waiting,0,0);
}
static void countDigit(HudPixel *buf,unsigned n,float opacity) {
    if(opacity<=0 || n>=5) return;
    glyphAt(buf,116+countOffset[n][0],76,countMask[n],0xfff);
    if(opacity>=1) return;
    for(int y=76;y<181;y++) for(int x=100;x<204;x++) {
        HudPixel *p=&buf[pixelIndex(x,y)];
        if(*p!=0xd211) *p=mixPixel(0xd211,*p,opacity);
    }
}
static void cancelCard(HudPixel *buf,unsigned data,int inset) {
    const int ms=(data>>13)*5;
    if(ms>=1250) return;
    const unsigned left=(data&1023)*5,total=(data>>10)&7;
    const float progress=total?left/(1000.f*total):1.f;
    const float rewind=ease(ms/310.f),shape=ease((ms-285)/275.f);
    const unsigned char *label=localizedLabel(4);
    const float radius=CountRadius-inset;
    const float half=fminf(120.f,label[0]*.5f+24.f);
    const float length=2*(half-42)*shape;
    const float r=radius+(42-radius)*shape;
    pill(buf,152-length*.5f,128,r,length,0xd211);
    if(ms<180 && left)
        countDigit(buf,(left-1)/1000,(1-ease(ms/180.f))*ease(left/125.f));
    if(ms<440) {
        const float shrink=ease((ms-285)/155.f);
        arc(buf,152,128,r,progress+(1-progress)*rewind);
        if(shrink>0) {
            const int span=(int)r;
            for(int y=128-span;y<128+span;y++) for(int x=152-span;x<152+span;x++) {
                const float dx=x+.5f-152,dy=y+.5f-128;
                if(dx*dx+dy*dy>(r-4)*(r-4)) continue;
                HudPixel *pixel=&buf[pixelIndex(x,y)];
                *pixel=mixPixel(*pixel,0xd211,shrink);
            }
        }
    }
    const float text=ease((ms-395)/185.f);
    if(text>0) drawLabel(buf,label,128+(int)(5*(1-text)),0,0xffff,text);
    if(ms>1010) {
        const float fade=1-ease((ms-1010)/240.f);
        for(int y=86;y<170;y++) for(int x=32;x<272;x++) {
            HudPixel *pixel=&buf[pixelIndex(x,y)];
            *pixel=(*pixel&4095)|((unsigned)((*pixel>>12)*fade+.5f)<<12);
        }
    }
}
static void drawInsetScene(HudPixel *buf,unsigned state,unsigned data,int age,int reveal,int inset) {
    if(state==10) cancelCard(buf,data,inset);
    else if(state>=11 && state<=15) {
        unsigned left=data&65535,total=data>>16;
        float amount=total?left/(1000.f*total):1;
        pill(buf,152,128,CountRadius-inset,0,0xd211);
        countDigit(buf,state-11,ease(left/125.f));
        arc(buf,152,128,CountRadius-inset,amount);
    } else if(state==ReturnScene) {
        const int paused=(data&SaveFromPause)!=0;
        // Fold the bars into an amber dot before the capsule leaves its slot.
        const int phase=paused && age<180?PauseMs*(180-age)/180:0;
        capsuleFrame(buf,data&~SaveFromPause,FlightEnd-age,FlightEnd,0,phase,paused);
    } else if(state==3) {
        capsuleFrame(buf,data,FlightEnd,FlightEnd,0,PauseMs-age,0);
    } else if(state==1) capsule(buf,data,age,reveal,0);
    else if(state==4) capsule(buf,0,age,reveal,1);
    else if(state>=5 && state<=8) saveCard(buf,state,data,age,reveal,inset);
}
static void drawScene(HudPixel *buf,unsigned state,unsigned data,int age,int reveal) {
    drawInsetScene(buf,state,data,age,reveal,0);
}

#ifndef OMNI_MENU_CARD
// Apply the setting to the final image exactly once, including the
// countdown, both flights and every frame of the save or error animation.
static inline void renderHud(HudPixel *buf,unsigned styled,unsigned data,int age,int reveal) {
    unsigned state=styled&15,percent=(styled>>4)&127;
    memset(buf,0,HudWidth*HudHeight*sizeof(*buf));
    if(percent>=100) return;
    drawScene(buf,state,data,age,reveal);
    // Expand the packed drawing palette in place. Scale the 8-bit alpha,
    // never the RGB values, so adjacent slider positions stay distinct.
    uint32_t alpha[16];
    for(unsigned a=0;a<16;a++) alpha[a]=((a*17*(100-percent)+50)/100)<<24;
    for(unsigned i=0;i<HudWidth*HudHeight;i++) {
        unsigned c=buf[i];
        if(c) buf[i]=alpha[c>>12]|(((c&15)|((c&240)<<4)|((c&3840)<<8))*17);
    }
}

#endif
