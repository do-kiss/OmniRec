#include <assert.h>
#include <stdio.h>
#include "hud/indicator.h"
#include "launcher_protocol.h"
static HudPixel pixels[HudWidth*HudHeight],live[HudWidth*HudHeight];
static unsigned alpha(int x,int y) { return pixels[pixelIndex(x,y)]>>24; }
static int extent(int y) {
    for(int x=HudWidth-1;x>=0;x--) if(alpha(x,y)) return x;
    return -1;
}
static void pauseAnimation(void) {
    uint64_t until=0;
    assert(pauseAge(&until,0,3,500)==-1); // reopening a paused HUD
    assert(pauseAge(&until,1,3,600)==PauseMs);
    assert(pauseAge(&until,3,3,700)==PauseMs-100);
    assert(pauseAge(&until,3,1,700)==PauseMs-100);
    assert(pauseAge(&until,1,1,800)==PauseMs && !until);
    assert(pauseAge(&until,1,1,860)==-1);
    assert(pauseAge(&until,1,3,900)==PauseMs);
    assert(pauseAge(&until,3,3,1140)==0 && !until);
    assert(pauseAge(&until,3,3,1600)==-1);
    assert(pauseAge(&until,3,1,1700)==0);
    assert(pauseAge(&until,1,5,1740)==-1 && !until);
    for(hudSlot=0;hudSlot<6;++hudSlot) {
        const unsigned time=hudSlot%2?3723:12;
        renderHud(live,1,time,FlightEnd,FlightEnd);
        renderHud(pixels,3,time,PauseMs,0);
        assert(!memcmp(pixels,live,sizeof live));
        for(int age=PauseMs;age>=0;age-=PauseFrameMs) {
            renderHud(pixels,3,time,age,0);
            for(int y=bannerY();y<bannerY()+BannerHeight;++y)
                for(int x=HudWidth-BannerWidth+143;x<HudWidth;++x)
                    assert(pixels[pixelIndex(x,y)]==live[pixelIndex(x,y)]);
        }
        // The first return frame must exactly match the paused timer, even
        // with hours visible. No red core or label during the return flight.
        renderHud(live,ReturnScene,time|SaveFromPause,0,0);
        assert(!memcmp(pixels,live,sizeof live));
        for(int ms=0;ms<=ReturnMs;ms+=15) {
            renderHud(pixels,ReturnScene,time|SaveFromPause,ms,0);
            for(unsigned i=0;i<HudWidth*HudHeight;i++)
                assert(pixels[i]!=0xff3333ff && pixels[i]!=0xff6666ff);
            if(ms>=180) {
                const HudPose p=hudPose(ReturnScene,ms);
                assert(pixels[pixelIndex((int)p.cx,(int)p.cy)]==0xff33bbff);
            }
        }
        renderHud(pixels,5,time|SaveFromPause,0,0);
        assert(pixels[pixelIndex(152,128)]==0xff33bbff);
        renderHud(pixels,5,time,0,0);
        assert(pixels[pixelIndex(152,128)]==0xff3333ff);
        renderHud(pixels,6,time|SaveFromPause,1400,550);
        renderHud(live,6,time,1400,550);
        assert(!memcmp(pixels,live,sizeof live));
    }
    puts("Pause: reversible 240 ms, idle redraw gate, fixed timer, amber return and spinner handoff OK");
}
int main(void) {
    pauseAnimation();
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
                const uint32_t scene=3u|(35u<<4)|((unsigned)seconds<<11);
                const uint64_t packet=omniHudEncode(scene)|((uint64_t)hudSlot<<32)|
                    (20ull<<40)|(35ull<<48)|(13ull<<56);
                assert(((packet>>32)&7)==hudSlot && (uint32_t)(packet>>40)==0x0d2314);
                assert(omniHudDecode(packet)==scene);
                // A resident launcher that only understands the old fields
                // must draw a frozen capsule, not an empty layer.
                assert((packet&15)==1 && (uint32_t)packet>>11==(unsigned)seconds);
                renderHud(pixels,(uint32_t)packet&0x7ff,(uint32_t)packet>>11,FlightEnd,FlightEnd);
                assert(extent(bannerY()+37)==HudWidth-1);
                memcpy(live,pixels,sizeof live);
                renderHud(pixels,omniHudDecode(packet)&0x7ff,omniHudDecode(packet)>>11,0,0);
                assert(hudPose(3,0).x==hudPose(1,FlightEnd).x);
                assert(hudPose(3,0).y==hudPose(1,FlightEnd).y);
                assert(extent(bannerY()+37)==HudWidth-1);
                const int left=HudWidth-BannerWidth;
                const unsigned amber=0xa633bbff;
                for(int i=0;i<2;i++)
                    assert(pixels[pixelIndex(left+29+i*17,bannerY()+37)]==amber);
                unsigned ink=0;
                for(int y=bannerY();y<bannerY()+BannerHeight;y++) for(int x=left+66;x<HudWidth;x++) {
                    const unsigned index=pixelIndex(x,y);
                    if(x>=left+143) assert(pixels[index]==live[index]); // white clock, exact position
                    else if(live[index]==0xa66666ff) {
                        assert(pixels[index]==amber);
                        ++ink;
                    }
                }
                assert(ink>100);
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
