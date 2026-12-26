#pragma once
#include <stratosphere.hpp>
#include <atomic>
#include "../../mapping_result.h"
extern "C" void MappingCounts(unsigned,unsigned,unsigned,u64,u64,u64);
extern "C" unsigned CheckCaptureMapping(u64);

// Match libnx hidsysIsUsingCustomButtonConfig / hidsysIsAnyCustomButtonConfigEnabled.
// Only suppress Capture-only mappings for HOME. Never retain pad IDs or input data.
#define OMNI_MAPPING_PROBE(C,H) \
    AMS_SF_METHOD_INFO(C,H,1271,Result,UsingCustom,(sf::Out<bool> out, u64 id),(out,id)) \
    AMS_SF_METHOD_INFO(C,H,1272,Result,AnyCustom,(sf::Out<bool> out),(out))
AMS_SF_DEFINE_MITM_INTERFACE(ams::mitm::applet, IMappingProbe, OMNI_MAPPING_PROBE, 0x4F524D50)

namespace ams::mitm::applet {
    class MappingProbe : public sf::MitmServiceImplBase {
        inline static constinit std::atomic<unsigned> opens{}, perPad{}, anyPad{};
        inline static constinit std::atomic<u64> lastPerPad{},lastAnyPad{},decision{};
    public:
        using MitmServiceImplBase::MitmServiceImplBase;
        inline static constinit std::atomic<bool> closing{};
        static bool ShouldMitm(const sm::MitmProcessInfo &client) {
            return !closing.load() && client.program_id.value==ncm::SystemAppletId::Qlaunch.value;
        }
        static void connected() { ++opens; }
        Result UsingCustom(sf::Out<bool> out,u64 id) {
            const auto when=armGetSystemTick();
            const unsigned result=closing.load()?unsigned(MappingInactive):CheckCaptureMapping(id);
            // One dispatch worker. Keep the last verdict and cumulative count together.
            const u64 hidden=(decision.load()>>32)+(result==MappingCaptureOnly);
            decision=(hidden<<32)|result;
            lastPerPad=when;
            ++perPad;
            if(result==MappingCaptureOnly) {
                out.SetValue(false);
                R_SUCCEED();
            }
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }
        Result AnyCustom(sf::Out<bool>) {
            lastAnyPad=armGetSystemTick();
            ++anyPad;
            R_THROW(sm::mitm::ResultShouldForwardToSession());
        }
        // Read on the controller thread. Never log or open SD from the HID path.
        static void report() {
            MappingCounts(opens.load(),perPad.load(),anyPad.load(),
                armTicksToNs(lastPerPad.load())/1000000,armTicksToNs(lastAnyPad.load())/1000000,decision.load());
        }
    };
    static_assert(IsIMappingProbe<MappingProbe>);
}
