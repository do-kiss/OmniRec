#pragma once
#include <stratosphere.hpp>
#include <atomic>
#include "mapping_result.h"
extern "C" unsigned CheckCaptureMapping(u64);

// Match libnx hidsysIsUsingCustomButtonConfig / hidsysIsAnyCustomButtonConfigEnabled.
// Only suppress Capture-only mappings for HOME. Never retain pad IDs or input data.
#define OMNI_MAPPING_PROBE(C,H) \
    AMS_SF_METHOD_INFO(C,H,1271,Result,UsingCustom,(sf::Out<bool> out, u64 id),(out,id)) \
    AMS_SF_METHOD_INFO(C,H,1272,Result,AnyCustom,(sf::Out<bool> out),(out))
AMS_SF_DEFINE_MITM_INTERFACE(ams::mitm::applet, IMappingProbe, OMNI_MAPPING_PROBE, 0x4F524D50)

namespace ams::mitm::applet {
    class MappingProbe : public sf::MitmServiceImplBase {
    public:
        using MitmServiceImplBase::MitmServiceImplBase;
        inline static constinit std::atomic<bool> closing{};
        static bool ShouldMitm(const sm::MitmProcessInfo &client) {
            return !closing.load() && client.program_id.value==ncm::SystemAppletId::Qlaunch.value;
        }
        Result UsingCustom(sf::Out<bool> out,u64 id) {
            const unsigned result=closing.load()?unsigned(MappingInactive):CheckCaptureMapping(id);
            if(result==MappingCaptureOnly) {
                out.SetValue(false);
                R_SUCCEED();
            }
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }
        Result AnyCustom(sf::Out<bool>) {
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }
    };
    static_assert(IsIMappingProbe<MappingProbe>);
}
