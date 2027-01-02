#pragma once
#include <atomic>
#include "mapping_ownership.hpp"
#include "service_manager.hpp"
#include "logger.hpp"

namespace ams::mitm::applet {
// The only owned field is hardware_button_capture. Re-read everything else
// before each write. A recovery slot is flushed before changing the controller.
template<class FS>
class CaptureButton : private MappingOwnership {
    bool loaded=false,sys=false,attached=false,requested=false;
    // A refresh can be armed before the first controller appears.
    bool mapped=false,liteError=false;
    std::atomic<unsigned> failures{0};
    std::atomic<bool> pulseFailed{false};
    bool armed=false,candidate=false;
    u64 pressedAt=0;
    u64 tapSource=0;
    static constexpr u64 ReplayMs=1000;
    unsigned intervalMs=0;
    unsigned taps=0,tapHint=0;
    u64 gestureId=0;
    bool transientDebug=false;
    u64 lastUp=0,releaseAt=0;
    void resetTaps() {
        armed=candidate=false;
        taps=0;
    }
    // Service the release from the input loop. Never sleep for a replay while
    // holding the input lock. Also release before closing the HID session.
    void releasePulse() {
        if(!releaseAt) return;
        auto *srv=hiddbgGetServiceSession();
        const auto release=serviceDispatch(srv,132);
        if(R_FAILED(release)) {
            const u64 up=0;
            const auto neutral=serviceDispatchIn(srv,131,up);
            const auto retry=serviceDispatch(srv,132);
            LogLine("capture: release rc=0x%x neutral=0x%x retry=0x%x",release,neutral,retry);
            pulseFailed=R_FAILED(retry);
            if(pulseFailed && R_FAILED(neutral)) return;
        }
        releaseAt=0;
        if(transientDebug) { hiddbgExit(); transientDebug=false; }
    }
    void systemPress(u64 now,bool replay) {
        resetTaps();
        const u64 down=1;
        auto *srv=hiddbgGetServiceSession();
        const auto press=serviceDispatchIn(srv,131,down);
        if(R_FAILED(press)) {
            pulseFailed=true;
            LogLine("capture: press rejected rc=0x%x",press);
            return;
        }
        releaseAt=now+(replay?ReplayMs:60);
    }
    // Only set() changes mapping ownership and opens/closes HID sessions.
    // Input pulses use hid:dbg. A concurrent HOME query uses hid:sys and
    // must not contend with the pulse that caused it.
    os::SdkMutex inputLock,mappingLock,cacheLock;
    // Never hold cacheLock across HID or filesystem calls. Replace the whole
    // connected set at once, including negative verdicts for other controllers.
    struct Snapshot {
        struct Entry {u64 pad; MappingResult verdict;} entries[16]{};
        unsigned count=0;
        Entry* findPad(u64 pad) {
            for(unsigned i=0;i<count;++i) if(entries[i].pad==pad) return &entries[i];
            return nullptr;
        }
    } cache;
    void publish(const Snapshot& next) {
        std::scoped_lock guard(cacheLock);
        cache=next;
    }
    alignas(0x1000) u8 work[0x1000]{};
    HiddbgHdlsSessionId session{};
    HiddbgHdlsStateList pads{};
    bool load() {
        if(loaded) return true;
        FS::prepare();
        for(unsigned i=0;i<16;i++) {
            Path file; path(file,i);
            if(FS::missing(file)) continue;
            Saved entry{};
            if(FS::read(file,&entry,sizeof entry)!=sizeof entry || !entry.valid()) {
                LogLine("capture: invalid recovery slot %u",i); return false;
            }
            saved[i]=entry;
        }
        loaded=true;
        return true;
    }
    bool remember(int slot,u64 key,u32 original) {
        if(slot<0 || original>=Disabled) return false;
        Path file; path(file,slot);
        constexpr auto tmp=OMNI_CONFIG_DIR "/capture.restore.tmp";
        if(!FS::missing(tmp) && !FS::remove(tmp)) return false;
        Saved entry{key,original,0x4f524350u^u32(key)^u32(key>>32)^original};
        if(!FS::write(tmp,{reinterpret_cast<const char*>(&entry),sizeof entry}) ||
           !FS::move(tmp,file)) return false;
        saved[slot]=entry;
        return true;
    }
    bool forget(int slot) {
        Path file; path(file,slot);
        if(!FS::remove(file) && !FS::missing(file)) return false;
        saved[slot]={};
        return true;
    }
    template<class Config,class Get,class Set>
    bool change(HidsysUniquePadId id,u64 key,bool disable,Get get,Set set,bool *liteAccepted=nullptr) {
        int slot=find(key);
        if(!disable && slot<0) return true;
        Config current{};
        auto rc=get(id,&current);
        // An unavailable Lite interface must not block a paired Joy-Con/Pro.
        // Leave pre-existing custom Capture assignments untouched.
        if(liteAccepted && disable && slot<0 &&
           (R_FAILED(rc) || current.hardware_button_capture!=HidcfgDigitalButtonAssignment_CaptureButton)) {
            if(R_FAILED(rc) && !liteError) LogLine("capture: Lite mapping read failed rc=0x%x",rc);
            liteError=R_FAILED(rc);
            *liteAccepted=false;
            return true;
        }
        if(liteAccepted) liteError=false;
        if(R_FAILED(rc)) { LogLine("capture: read mapping rc=0x%x",rc); return false; }
        const u32 before=current.hardware_button_capture;
        if(before>Disabled) return false;
        if(disable) {
            if(before==Disabled) return true; // also covers a user's own disabled key
            if(slot>=0) {
                // Do not overwrite a newer manual remap.
                if(before!=saved[slot].original) return false;
            } else {
                slot=find(0);
                if(!remember(slot,key,before)) {
                    LogLine("capture: recovery write failed slot=%d",slot);
                    return false;
                }
            }
        } else if(before!=Disabled) return forget(slot);
        Config latest{};
        const auto recheck=get(id,&latest);
        if(R_FAILED(recheck) || latest.hardware_button_capture!=before) {
            LogLine("capture: recheck rc=0x%x before=%u now=%u",recheck,before,latest.hardware_button_capture);
            return false;
        }
        latest.hardware_button_capture=disable?Disabled:saved[slot].original;
        rc=set(id,&latest);
        Config verify{};
        const auto readback=get(id,&verify);
        if(R_FAILED(rc) || R_FAILED(readback) ||
           verify.hardware_button_capture!=latest.hardware_button_capture) {
            LogLine("capture: %s failed type=%u target=%u read=%u set_rc=0x%x read_rc=0x%x",
                disable?"disable":"restore",unsigned(key>>56)-1,latest.hardware_button_capture,
                verify.hardware_button_capture,rc,readback);
            return false;
        }
        return disable || forget(slot);
    }
    bool sync(bool disable,bool requirePad) {
        HidsysUniquePadId ids[16]{};
        s32 n=0;
        const auto rc=hidsysGetUniquePadIds(ids,16,&n);
        if(R_FAILED(rc) || n<0 || n>16) {
            LogLine("capture: controller list rc=0x%x count=%d",rc,n); return false;
        }
        bool found=false,ok=true;
        for(int i=0;i<n;i++) {
            const auto id=ids[i];
            HidsysUniquePadType type{};
            const auto typeRc=hidsysGetUniquePadType(id,&type);
            if(R_FAILED(typeRc)) {
                LogLine("capture: type pad=%llx rc=0x%x",(unsigned long long)id.id,typeRc);
                ok=false;
                continue;
            }
            if(!eligible(id,type)) continue;
            const bool lite=type==HidsysUniquePadType_DebugPadController;
            u64 key=0;
            if(!identity(id,type,key)) {
                LogLine("capture: no stable controller identity type=%u",unsigned(type));
                ok=false; continue;
            }
            if(disable && find(key)<0) {
                bool supported=false;
                const auto support=hidsysIsCustomButtonConfigSupported(id,&supported);
                if(R_FAILED(support) || !supported) {
                    if(!lite || !liteError) LogLine("capture: unsupported type=%u rc=0x%x",unsigned(type),support);
                    if(lite) liteError=true;
                    else ok=false;
                    continue;
                }
            }
            bool accepted=true;
            if(type==HidsysUniquePadType_LeftController)
                ok&=change<HidcfgButtonConfigLeft>(id,key,disable,hidsysGetHidButtonConfigLeft,hidsysSetHidButtonConfigLeft);
            else if(type==HidsysUniquePadType_FullKeyController)
                ok&=change<HidcfgButtonConfigFull>(id,key,disable,hidsysGetHidButtonConfigFull,hidsysSetHidButtonConfigFull);
            else
                ok&=change<HidcfgButtonConfigEmbedded>(id,key,disable,hidsysGetHidButtonConfigEmbedded,
                                                      hidsysSetHidButtonConfigEmbedded,lite?&accepted:nullptr);
            found|=accepted;
        }
        if(requirePad && !found) LogLine("capture: no mappable controller, total=%d",n);
        if(!ok || (requirePad && !found)) return false;
        if(disable) {
            Snapshot next{};
            for(int i=0;i<n;++i)
                next.entries[next.count++]={ids[i].id,inspect(ids[i])};
            publish(next);
            if(mapped!=found) resetTaps();
            mapped=found;
        }
        return true;
    }
    bool pending() const {
        for(const auto& entry:saved) if(entry.key) return true;
        return false;
    }
    bool open(bool hdls) {
        if(sys && (!hdls || attached)) return true;
        SmUse sm;
        if(!sm.ok()) return false;
        if(!sys) {
            const auto rc=hidsysInitialize();
            if(R_FAILED(rc)) {LogLine("capture: hid:sys rc=0x%x",rc);return false;}
            sys=true;
        }
        if(!hdls) return true;
        const auto rc=hiddbgInitialize();
        if(R_FAILED(rc)) {LogLine("capture: hid:dbg rc=0x%x",rc);return false;}
        const auto attach=hiddbgAttachHdlsWorkBuffer(&session,work,sizeof work);
        if(R_FAILED(attach)) {
            LogLine("capture: HDLS attach rc=0x%x",attach);
            hiddbgExit();return false;
        }
        attached=true;
        resetTaps();
        pulseFailed=false;
        failures=0;
        return true;
    }
    void close() {
        if(attached) {
            releasePulse();
            const auto rc=hiddbgReleaseHdlsWorkBuffer(session);
            if(R_FAILED(rc)) LogLine("capture: HDLS release rc=0x%x",rc);
            hiddbgExit();attached=false;
        }
        if(sys) {hidsysExit();sys=false;}
    }
    bool dump(bool& pressed,unsigned *hint=nullptr,u64 *source=nullptr) {
        const auto rc=hiddbgDumpHdlsStates(session,&pads);
        if(R_FAILED(rc) || pads.total_entries<0 || pads.total_entries>16) {
            if(!failures) LogLine("capture: HDLS read rc=0x%x",rc);
            return false;
        }
        pressed=false;
        for(int i=0;i<pads.total_entries;i++)
            if(pads.entries[i].state.buttons&HiddbgNpadButton_Capture) {
                pressed=true;
                if(source) *source=pads.entries[i].handle.handle;
                const auto &d=pads.entries[i].device;
                // Preserve the player indicator across the multi-tap timeout.
                if(hint) *hint=unsigned(d.deviceType)|(unsigned(d.npadInterfaceType)<<8)|
                               (unsigned(pads.entries[i].state.indicator)<<16);
                break;
            }
        return true;
    }
public:
    MappingResult mappingResult(HidsysUniquePadId id,bool* cached=nullptr) {
        if(cached) *cached=false;
        std::unique_lock lk(mappingLock,std::try_to_lock);
        if(failures>=3 || pulseFailed) return MappingInactive;
        if(!lk.owns_lock()) {
            std::scoped_lock guard(cacheLock);
            const auto* entry=cache.findPad(id.id);
            if(!entry) return MappingBusy;
            if(cached) *cached=true;
            return entry->verdict;
        }
        if(!requested || !sys || !attached) return MappingInactive;
        const auto result=inspect(id);
        // A live user edit or disconnect supersedes the previous refresh.
        std::scoped_lock guard(cacheLock);
        if(auto* entry=cache.findPad(id.id)) entry->verdict=result;
        return result;
    }
    // Hold the same lock as open/close until libnx has retained the service.
    // With Capture mapped this is a reference increment, no new sm: session.
    bool retainLightService() {
        std::scoped_lock lk(inputLock);
        if(sys) return !R_FAILED(hidsysInitialize());
        SmUse sm;
        return sm.ok() && !R_FAILED(hidsysInitialize());
    }
    // Called with the recorder mutex. No controller IPC on the normal path.
    bool wantsMapping() const {return requested;}
    bool active() const {return requested && mapped;}
    bool needsPoll() const {return requested || pending();}
    bool set(bool disable,bool refresh=false) {
        std::scoped_lock lk(inputLock);
        std::scoped_lock mapping(mappingLock);
        if(!disable || !requested) publish({});
        if(!load()) return false;
        if(disable && requested && !refresh) return true;
        if(disable) {
            bool down=false;
            if(open(true) && (requested || (dump(down) && !down)) && failures<3 &&
               sync(true,!refresh)) {
                requested=true;
                return true;
            }
        }
        publish({});
        releasePulse();
        resetTaps();
        const bool restored=!pending() || (open(false) && sync(false,false));
        if(!restored) LogLine("capture: restore pending, will retry");
        requested=mapped=liteError=false;
        close();
        return !disable && restored;
    }
    // A replay bound to a combo also works with native Capture mapping.
    // Retain hid:dbg only for the pulse, without attaching an HDLS buffer.
    void replay(u64 now) {
        std::scoped_lock lk(inputLock);
        if(releaseAt) return;
        if(!attached) {
            SmUse sm;
            if(!sm.ok() || R_FAILED(hiddbgInitialize())) {
                LogLine("capture: replay service unavailable");
                return;
            }
            transientDebug=true;
        }
        systemPress(now,true);
        if(!releaseAt && transientDebug) { hiddbgExit(); transientDebug=false; }
    }
    bool read(bool shared,bool allowTap,u64 now,bool& fast,unsigned mask,unsigned gap,
              unsigned& event,unsigned& hint,u64 bindings) {
        std::scoped_lock lk(inputLock);
        event=0;
        if(releaseAt && now>=releaseAt) releasePulse();
        fast=requested || releaseAt;
        if(!requested) return shared;
        if(gestureId!=bindings || intervalMs!=gap) {resetTaps();gestureId=bindings;intervalMs=gap;}
        bool pressed=false;
        u64 source=0;
        if(!dump(pressed,&hint,&source)) {
            resetTaps();
            if(failures<3) ++failures;
            return false;
        }
        if(failures<3) failures=0;
        if(!mapped || !allowTap || shared || !pads.total_entries || failures || pulseFailed || releaseAt) {
            resetTaps();
            return pressed;
        }
        // A tap sequence belongs to one HDLS handle. An unrelated controller
        // joining or leaving must not cancel it or contribute the next tap.
        if(candidate || taps) {
            bool present=pressed && source==tapSource;
            if(!pressed) {
                for(int i=0;i<pads.total_entries;i++)
                    if(pads.entries[i].handle.handle==tapSource) { present=true; break; }
            }
            if(!present) resetTaps();
        }
        // A new down edge within the window reserves the next tap immediately.
        // Never fire the single while that button is still held.
        if(taps && !candidate && now-lastUp>intervalMs) {
            if(taps==1) systemPress(now,false);
            else if(taps==2 && (mask&1)) { event=2; hint=tapHint; }
            taps=0;
        }
        if(pressed) {
            if(armed) {
                armed=false;
                candidate=true;
                pressedAt=now;
                tapSource=source;
                tapHint=hint;
            }
        } else {
            armed=true;
            if(candidate) {
                candidate=false;
                if(now<=pressedAt || now-pressedAt>=450) taps=0;
                else if(!mask) systemPress(now,false);
                else {
                    lastUp=now;
                    // When both counts are assigned, wait for the third down
                    // edge or expiry. Never emit both events for one gesture.
                    ++taps;
                    if((taps==2 && mask==1) || (taps==3 && (mask&2))) {
                        event=taps;
                        hint=tapHint;
                        taps=0;
                    }
                }
            }
        }
        return pressed;
    }
};
}
