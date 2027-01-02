#pragma once
#include "mapping_result.h"
#include <cstdio>

namespace ams::mitm::applet {
// The launcher and recorder must agree on the exact recovery format and
// attribution rules. This class never writes to disk or to a controller.
class MappingOwnership {
protected:
    static constexpr u32 Disabled=HidcfgDigitalButtonAssignment_Invalid;
    struct Saved {
        u64 key{};
        u32 original{},check{};
        bool valid() const {
            return key && original<Disabled &&
                check==(0x4f524350u^u32(key)^u32(key>>32)^original);
        }
    };
    Saved saved[16]{};
    static_assert(sizeof(Saved)==16);
    using Path=char[96];
    void path(Path& out,unsigned i) {
        std::snprintf(out,sizeof out,OMNI_CONFIG_DIR "/capture-%02u.restore",i);
    }
    int find(u64 key) const {
        for(int i=0;i<16;i++) if(saved[i].key==key) return i;
        return -1;
    }
    template<class Config,class Get,class Check>
    static MappingResult checkMapping(HidsysUniquePadId id,Get get,Check check) {
        Config current{};
        if(R_FAILED(get(id,&current))) return MappingReadError;
        if(current.hardware_button_capture!=Disabled) return MappingOther;
        // Validate a local copy only. Other assignments must all be default.
        current.hardware_button_capture=HidcfgDigitalButtonAssignment_CaptureButton;
        bool normal=false;
        if(R_FAILED(check(&current,&normal))) return MappingReadError;
        return normal?MappingCaptureOnly:MappingOther;
    }
    // Lite on HOS 23 reports the integrated controls as type 4. Never
    // treat an external debug pad as the built-in controller.
    static bool eligible(HidsysUniquePadId id,HidsysUniquePadType type) {
        if(type!=HidsysUniquePadType_DebugPadController)
            return type==HidsysUniquePadType_Embedded || type==HidsysUniquePadType_LeftController ||
                   type==HidsysUniquePadType_FullKeyController;
        HidNpadInterfaceType iface{};
        if(R_FAILED(hidsysGetUniquePadInterface(id,&iface)) || iface!=HidNpadInterfaceType_Unknown4)
            return false;
        HidsysUniquePadId pads[2]{};
        s32 count=0;
        return !R_FAILED(hidsysGetUniquePadsFromNpad(HidNpadIdType_Handheld,pads,2,&count)) &&
               count==1 && pads[0].id==id.id;
    }
    static bool identity(HidsysUniquePadId id,HidsysUniquePadType type,u64& key) {
        key=(u64(type)+1)<<56;
        // Integrated controls have no Bluetooth address. Keep type 4 in
        // its own recovery slot to avoid claiming a type 0 mapping.
        if(type==HidsysUniquePadType_Embedded || type==HidsysUniquePadType_DebugPadController) return true;
        BtdrvAddress address{};
        if(R_FAILED(hidsysGetUniquePadBluetoothAddress(id,&address))) return false;
        u64 mac=0;
        for(auto b:address.address) mac=(mac<<8)|b;
        if(!mac || mac==0xffffffffffffULL) return false;
        key|=mac;
        return true;
    }
public:
    MappingResult inspect(HidsysUniquePadId id) const {
        HidsysUniquePadId ids[16]{};
        s32 n=0;
        if(R_FAILED(hidsysGetUniquePadIds(ids,16,&n)) || n<0 || n>16) return MappingReadError;
        bool present=false;
        for(int i=0;i<n;++i) present|=ids[i].id==id.id;
        if(!present) return MappingDisconnected;
        HidsysUniquePadType type{};
        if(R_FAILED(hidsysGetUniquePadType(id,&type))) return MappingReadError;
        if(!eligible(id,type)) return MappingUnsupported;
        u64 key=0;
        if(!identity(id,type,key)) return MappingReadError;
        const int slot=find(key);
        if(slot<0 || !saved[slot].valid() ||
           saved[slot].original!=HidcfgDigitalButtonAssignment_CaptureButton) return MappingUnowned;
        bool custom=false;
        if(R_FAILED(hidsysIsUsingCustomButtonConfig(id,&custom))) return MappingReadError;
        if(!custom) return MappingNotCustom;
        if(type==HidsysUniquePadType_LeftController)
            return checkMapping<HidcfgButtonConfigLeft>(id,hidsysGetHidButtonConfigLeft,hidsysIsDefaultButtonConfigLeft);
        if(type==HidsysUniquePadType_FullKeyController)
            return checkMapping<HidcfgButtonConfigFull>(id,hidsysGetHidButtonConfigFull,hidsysIsDefaultButtonConfigFull);
        return checkMapping<HidcfgButtonConfigEmbedded>(id,hidsysGetHidButtonConfigEmbedded,hidsysIsDefaultButtonConfigEmbedded);
    }
    // A missing slot is normal. Reject unreadable, duplicate or broken records.
    template<class Read> MappingResult preload(Read read) {
        MappingOwnership snapshot{};
        bool eligible=false;
        for(unsigned i=0;i<16;++i) {
            Path file;
            path(file,i);
            Saved entry{};
            const int bytes=read(file,&entry,sizeof entry);
            if(bytes==0) continue;
            if(bytes!=int(sizeof entry) || !entry.valid() || snapshot.find(entry.key)>=0)
                return MappingReadError;
            snapshot.saved[i]=entry;
            if(entry.original==HidcfgDigitalButtonAssignment_CaptureButton) eligible=true;
        }
        *this=snapshot;
        return eligible?MappingCaptureOnly:MappingUnowned;
    }
};
}
