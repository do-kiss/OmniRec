#pragma once
// Shared by both settings views. Topology checks only read shared memory.
// Probe once on entry or source change, then back off on failures.
struct FeedbackAvailability {
    inline static unsigned target=0;
    inline static u64 signature=0,next=0,settle=0,retry=0;
    inline static unsigned available=0,blocked=0;
    inline static u64 lightId=0,probeAt=0;
    inline static unsigned backoff=0;
    inline static bool denied=false;
    unsigned slot=0,caps=0;
    // Ultrahand merges only handheld and P1. Never attribute UI input to
    // another player pressing the same key in the game underneath the menu.
    static unsigned inputSlot(u64 down,bool touch=false) {
        if(touch) return 9;
        if(!down) return 0;
        unsigned found=0;
        for(unsigned s : {9u,1u}) {
            PadState pad{};
            padInitializeWithMask(&pad,1ull<<unsigned(fb::Controller::id(s)));
            padUpdate(&pad);
            if(!(padGetButtons(&pad)&down)) continue;
            if(found) return 0;
            found=s;
        }
        return found;
    }
    bool refreshDevices(u64 down=0,bool touch=false,bool entering=false) {
        const auto now=uiTime();
        const auto input=inputSlot(down,touch);
        const bool due=probeAt && now>=probeAt;
        if(entering || down || input || now>=next || due || (retry && now>=retry)) {
            const auto selected=(input || down)?input:target;
            const auto live=selected?fb::Controller::topology(selected):0;
            const bool changed=target!=selected || signature!=live;
            if(entering || changed || due || !next || (settle && now>=settle) || (retry && now>=retry)) {
                target=selected;
                signature=live;
                if(changed || now>=retry) blocked=0;
                if(changed) available=0;
                unsigned uncertain=0;
                u64 id=0;
                const auto detected=fb::Controller::capabilities(target,uncertain,&id);
                const bool fresh=changed || (id && id!=lightId);
                if(fresh) {
                    lightId=id;
                    denied=false;
                    probeAt=backoff=0;
                }
                if((detected&fb::Controller::LightAvailable) &&
                   (fresh || entering || due || !(available&fb::Controller::LightAvailable))) {
                    const auto result=probeHomeLight(target,id);
                    if(result!=fb::ProbeDeferred) denied=result==fb::ProbeRejected;
                    if(result==fb::ProbeAccepted) probeAt=backoff=0;
                    else {
                        // Never restore a rejected channel based on time or
                        // firmware alone. Only a successful write restores it.
                        probeAt=now+(backoff==0?2500:backoff==1?10000:30000);
                        if(backoff<2) ++backoff;
                    }
                } else if(due) probeAt=0;
                available=detected|(available&uncertain);
                settle=changed && live?now+700:0;
                retry=blocked?retry:uncertain?now+2500:0;
            }
            if(!down || changed) next=now+350;
        }
        const auto mask=available&~blocked&~(denied?unsigned(fb::Controller::LightAvailable):0u);
        const bool changed=slot!=target || caps!=mask;
        slot=target;
        caps=mask;
        return changed;
    }
    void observe(unsigned result) {
        if(slot!=target || !(result&2)) return;
        unsigned rejected=(result>>4)&3;
        if((rejected&fb::Controller::LightAvailable) && slot && lightId) {
            // A real pattern can still fail after a successful dark write.
            // In that case wait for explicit re-entry or a source change.
            denied=true;
            probeAt=0;
            rejected&=~fb::Controller::LightAvailable;
        }
        if(rejected) {
            blocked|=rejected;
            retry=uiTime()+4000;
        } else {
            // Busy motor, service failure or new hardware: recheck actual
            // support once, without disabling the other channel.
            settle=uiTime()+700;
        }
    }
};
