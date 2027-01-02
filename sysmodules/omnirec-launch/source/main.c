// OmniRec controller. Only acquire VI and a framebuffer for visible scenes.
#include <switch.h>
#include "launcher_protocol.h"
#include "omni_version.h"
#include <string.h>

u32 __nx_nv_transfermem_size=0x40000;
NvServiceType __nx_nv_service_type=NvServiceType_System;
extern u64 __nx_vi_layer_id;
static Service ctl;
static ViDisplay display;
static ViLayer layer;
static NWindow window;
static Framebuffer fb;

#include "hud/indicator.h"
static unsigned countAlpha,capAlpha;
static u64 indicator(void) {
    u64 on=0;
    if(R_FAILED(serviceDispatchOut(&ctl,24,on))) return 0;
    hudLanguage=(unsigned)(on>>56);
    hudSlot=(on>>32)&7;
    if(hudSlot>=6) hudSlot=2;
    countAlpha=(on>>40)&127;
    capAlpha=(on>>48)&127;
    return omniHudDecode(on)|(on&OMNI_HUD_PAUSED);
}
static Result addStack(u32 stack) {
    const struct { u32 stack,pad; u64 id; } in={stack,0,layer.layer_id};
    return serviceDispatchIn(viGetSession_IManagerDisplayService(),6000,in);
}
static bool paint(u32 state,u32 data,int age,int reveal) {
    s32 slot;
    if(R_FAILED(nwindowDequeueBuffer(&window,&slot,NULL))) return false;
    u8 *base=(u8 *)fb.buf+slot*fb.fb_size;
    renderHud((u32*)base,state,data,age,reveal);
    armDCacheFlush(base,fb.fb_size);
    return R_SUCCEEDED(nwindowQueueBuffer(&window,slot,NULL));
}
static void showHud(void) {
    __nx_vi_layer_id=0;
    if(!indicator() || R_FAILED(viInitialize(ViServiceType_Manager))) goto finish;
    if(R_FAILED(viOpenDefaultDisplay(&display))) goto vi;
    if(R_FAILED(viCreateManagedLayer(&display,(ViLayerFlags)0,0,&__nx_vi_layer_id))) goto display_done;
    if(R_FAILED(viCreateLayer(&display,&layer))) goto destroy;
    s32 z=250;
    if(R_FAILED(viGetZOrderCountMax(&display,&z)) || z<=0) z=250;
    if(R_FAILED(viSetLayerScalingMode(&layer,ViScalingMode_FitToLayer)) ||
       R_FAILED(viSetLayerZ(&layer,z)) || R_FAILED(addStack(ViLayerStack_Default))) goto destroy;
    addStack(ViLayerStack_Lcd);
    if(R_FAILED(viSetLayerSize(&layer,HudWidth,HudHeight)) ||
       R_FAILED(viSetLayerPosition(&layer,808.0f,412.0f)) ||
       R_FAILED(nwindowCreateFromLayer(&window,&layer))) goto destroy;
    if(R_FAILED(framebufferCreate(&fb,&window,HudWidth,HudHeight,PIXEL_FORMAT_RGBA_8888,2))) goto window_done;

    u32 last=0;
    int layerX=808,layerY=412;
    HudTransition motion={0};
    u64 began=0,confirmed=0,next=0,pauseUntil=0;
    bool saveFromPause=false;
    int returnOffset=0;
    for(;;) {
        const u64 incoming=indicator();
        // Finish a visible entrance before changing the pip. Never teleport
        // a flying or expanding capsule to its destination on an early pause.
        const u32 packet=(incoming&15)==3 && motion.armed?((u32)incoming&~15u)|1u:(u32)incoming;
        const u32 state=packet&15,style=packet&0x7f0;
        u32 data=packet>>11;
        if(!state) break;
        const bool card=state>=5 && state<=8;
        const bool counting=state>=11 && state<=15;
        if(counting) data=((packet>>24)<<16)|(data&8191);
        const u64 now=armTicksToNs(armGetSystemTick())/1000000;
        int age=0,reveal=0;
        u32 scene=state;
        if(card) {
            const bool noCapsule=packet>>31;
            data&=0xfffff;
            if(!began) {
                began=now;
                saveFromPause=(incoming&OMNI_HUD_PAUSED) || (last&15)==3;
                returnOffset=noCapsule?ReturnMs:motion.reverseOffset;
            }
            if(saveFromPause) data|=SaveFromPause;
            age=(int)(now-began)+returnOffset;
            if(age<ReturnMs) scene=ReturnScene;
            else {
                age-=ReturnMs;
                if(state!=5 && age>=850) {
                    if(!confirmed) confirmed=now;
                    reveal=(int)(now-confirmed);
                    if(reveal>=1800) { serviceDispatch(&ctl,29); break; }
                } else scene=5;
            }
        } else began=confirmed=0;
        if(counting) motion=(HudTransition){.armed=1};
        if(state==3) motion=(HudTransition){0};
        bool moving=state==10 || scene==ReturnScene || (card && age<400);
        if(state==1 || state==4) {
            age=outwardAge(&motion,state==1,now);
            scene=age<ExpandStart?4:1;
            reveal=age;
            moving=motion.armed && (state==1 || !motion.parked);
        }
        const int liveMs=pauseAge(&pauseUntil,last&15,state,now);
        const bool changing=liveMs>=0;
        if(changing) {
            scene=3;
            age=liveMs;
        }
        // Throttle countdown packets independently of the 1 ms source clock.
        if((last&15)!=state || (!counting && state!=10 && packet!=last) ||
           (changing && (!pauseUntil || now>=next)) ||
           ((moving || counting || card) && now>=next)) {
            HudPose p=hudPose(scene,age);
            if(p.x!=layerX || p.y!=layerY) {
                if(!moving && last && !paint(0,0,0,0)) break;
                if(R_FAILED(viSetLayerPosition(&layer,(float)p.x,(float)p.y))) break;
                layerX=p.x;
                layerY=p.y;
            }
            u32 fade=style;
            if(scene==ReturnScene || ((scene==1 || scene==4) && motion.armed)) {
                const float t=scene==ReturnScene ? 1-ease((float)age/ReturnMs) : ease((float)age/ArrivalMs);
                fade=((u32)(countAlpha*(1-t)+capAlpha*t+.5f))<<4;
            }
            if(!paint(scene|fade,data,age,reveal)) break;
            if(!changing && (state==4 || state==1)) {
                // Reverse from the last presented frame if stopped mid-flight.
                if(age>=ArrivalMs) motion.parked=1;
                motion.reverseOffset=scene==4?ReturnMs-age:FlightEnd-age;
                if(age>=FlightEnd) motion=(HudTransition){0};
            }
            last=packet;
            next=now+(changing?PauseFrameMs:moving?16:counting?25:30);
        }
        svcSleepThread(moving?4000000:(changing || counting)?8000000:12000000);
    }
    framebufferClose(&fb);
window_done:
    nwindowClose(&window);
destroy:
    // Close the opened layer as well as the manager's allocation. The
    // controller can create many layers without a process exit in between.
    if(layer.initialized) viCloseLayer(&layer);
    layer.layer_id=__nx_vi_layer_id;
    viDestroyManagedLayer(&layer);
display_done:
    viCloseDisplay(&display);
vi:
    viExit();
finish:
    serviceDispatch(&ctl,23); // Acknowledge after destroying the layer.
}

void Launcher(bool warm);
bool Running(u64 tid);
bool ConnectMappingService(void);
void ReportMappingFailure(Service *service);
int RunController(u64 expected,bool warm) {
    const u64 core=0x420000000524543Aull;
    // A may already have committed to unregistering. Allow one cold
    // restart in that case, never restart after an intentional shutdown.
    bool launched=false, enabled=false;
    const SmServiceName name=smEncodeName("omrec");
    for(int n=0;n<400;++n) {
        if(!Running(core)) {
            if(launched) break;
            Launcher(warm);
            launched=true;
            if(!Running(core)) break;
        }
        u8 present=0;
        if(R_FAILED(tipcDispatchInOut(smGetServiceSessionTipc(),65100,name,present))) break;
        if((present&1) && R_SUCCEEDED(smGetService(&ctl,"omrec"))) {
            // A parked process can outlive a file replacement. Never revive
            // a different build or drive its HUD with this controller.
            const u64 probe=0;
            u64 actual=0;
            _Static_assert(sizeof(OMNI_VERSION)<=8,"version IPC size");
            if(R_FAILED(serviceDispatchInOut(&ctl,30,probe,actual)) || actual!=expected) {
                serviceClose(&ctl);
                break;
            }
            const u32 abi=OMNI_LAUNCH_ABI;
            u32 accepted=0;
            if(R_FAILED(serviceDispatchInOut(&ctl,35,abi,accepted)) || accepted!=abi) {
                serviceClose(&ctl);
                break;
            }
            // Install the live query path before changing the mapping. The
            // control service serializes mapping queries with command 25.
            if(!Running(0x420000000524543Bull)) { serviceClose(&ctl); break; }
            if(!ConnectMappingService()) {
                // Never change Capture while HOME queries have no path to A.
                serviceClose(&ctl);
                svcSleepThread(25000000);
                continue;
            }
            const u32 enable=1;
            u32 refused=1;
            const Result rc=serviceDispatchInOut(&ctl,25,enable,refused);
            if(R_SUCCEEDED(rc) && !refused) { enabled=true; break; }
            serviceClose(&ctl);
            if(R_SUCCEEDED(rc) && refused!=2) break;
        }
        svcSleepThread(25000000);
    }
    if(!enabled) return 1;
    ReportMappingFailure(&ctl);
    for(;;) {
        u32 state=0;
        if(R_FAILED(serviceDispatchOut(&ctl,27,state))) break;
        if(!state) break;
        if(state==2) showHud();
        svcSleepThread(50000000);
    }
    serviceClose(&ctl);
    return 0;
}
