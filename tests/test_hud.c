#include <assert.h>
#include <stdio.h>
#include "../launcher/source/indicator.h"
static HudPixel pixels[HudWidth*HudHeight];
static unsigned alpha(int x,int y) { return pixels[pixelIndex(x,y)]>>24; }
static int extent(int y) {
    for(int x=HudWidth-1;x>=0;x--) if(alpha(x,y)) return x;
    return -1;
}
int main(void) {
    for(hudSlot=0;hudSlot<6;hudSlot++) {
        for(int late=0;late<2;late++) {
            HudTransition m={.armed=1};
            int first=late?2000:100;
            for(int ms=0;ms<ArrivalMs;ms+=10) {
                int t=outwardAge(&m,ms>=first,ms);
                assert(t==ms);
                renderHud(pixels,4,0,t,t);
            }
            int start=late?first:ArrivalMs;
            if(late) {
                assert(outwardAge(&m,0,ArrivalMs)==ArrivalMs);
                m.parked=1;
                assert(outwardAge(&m,0,first-1)==ArrivalMs);
            }
            renderHud(pixels,4,0,ArrivalMs,ArrivalMs);
            static HudPixel parked[HudWidth*HudHeight];
            memcpy(parked,pixels,sizeof pixels);
            int y=bannerY()+37;
            int prev=extent(y),changes=0;
            for(int dt=0;dt<=ExpandMs;dt+=8) {
                int age=outwardAge(&m,1,start+dt);
                assert(age==ExpandStart+dt);
                renderHud(pixels,1,3723,age,age);
                if(!dt) assert(!memcmp(parked,pixels,sizeof pixels));
                int right=extent(y);
                assert(right>=prev);
                changes+=right>prev;
                prev=right;
            }
            assert(changes>20 && prev==HudWidth-1);
            for(int seconds=0;seconds<360000;seconds+=35999) {
                renderHud(pixels,1,seconds,FlightEnd,FlightEnd);
                int edge=0;
                for(int j=0;j<HudHeight;j++) for(int i=0;i<HudWidth;i++) {
                    unsigned a=alpha(i,j);
                    if(a) assert(j>=bannerY() && j<bannerY()+BannerHeight && i>=HudWidth-BannerWidth);
                    if(a && a<238) edge++;
                }
                assert(edge>50);
            }
            for(int t=0;t<=ReturnMs;t+=12) renderHud(pixels,ReturnScene,3723,t,0);
        }
    }
    for(unsigned digit=1;digit<=5;digit++) {
        static HudPixel before[HudWidth*HudHeight];
        unsigned left=digit*1000-625;
        renderHud(before,10+digit,(5<<16)|left,0,0);
        renderHud(pixels,10,(5<<10)|(left/5),0,0);
        assert(memcmp(pixels,before,sizeof pixels)==0);
    }
    for(hudLanguage=0;hudLanguage<14;hudLanguage++) {
        for(int k=0;k<5;k++) {
            const unsigned char *p=hudLabels[hudLanguage][k];
            int w=*p++, h=*p++, ink=0;
            assert(w>0 && w<=(k==4?208:232) && h>0 && h<=(k==4?41:34));
            if(hudLanguage==1 || hudLanguage==2) assert(h>=(k==4?39:33));
            for(int y=0;y<h;++y) {
                int x=0;
                while(x<w) { ink+=*p&15; x+=1+(*p++>>4); }
                assert(x==w);
            }
            assert(ink>0);
            if(k<4) renderHud(pixels,5+k,359999,1450,600);
            else {
                for(int t=0;t<=1250;t+=10) {
                    renderHud(pixels,10,(t/5<<13)|(3<<10)|220,0,0);
                    if(t<=1100) assert(alpha(152,128)>0);
                    if(t==1240 || t==1250) for(int y=0;y<HudHeight;++y) assert(extent(y)==-1);
                    if(t==700) {
                        assert(alpha(152,86) && alpha(152,169));
                        int white=0;
                        for(int y=112;y<=144;y++) for(int x=48;x<256;x++)
                            white+=(pixels[pixelIndex(x,y)]&255)>180;
                        assert(white>60);
                    }
                }
            }
        }
    }
    hudLanguage=0;
    for(unsigned d=0;d<10;++d) {
        assert(elapsedMask[d][0]<=25 && elapsedMask[d][1]==34);
    }
    for(int state=5;state<=8;state++) {
        renderHud(pixels,state,359999,1700,850);
        assert(extent(128)==152+SaveHalfWidth-1);
        for(int y=0;y<HudHeight;y++) {
            if(y<128-SaveHalfHeight || y>=128+SaveHalfHeight) assert(extent(y)==-1);
            if(y==117 || y==163) for(int x=45;x<259;x++) {
                assert(pixels[pixelIndex(x,y)]==0xff221111u);
            }
        }
        renderHud(pixels,state,359999,2650,1800);
        if(state!=5) for(int y=0;y<HudHeight;y++) assert(extent(y)==-1);
    }
    puts("All 70 HUD label masks fit and render OK");
    for(int state=5;state<=8;state++) for(int t=0;t<=1800;t+=20)
        renderHud(pixels,state,359999,t+850,t);
    puts("HUD: 6 slots, early/late first frame, 320 ms opening, antialiasing and clock bounds OK");
}
