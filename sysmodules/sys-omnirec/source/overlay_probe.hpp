/*
 * v0.7.14 overlay probe (overlay_probe.cpp): research only. Test builds
 * set SFT_OVL_PROBE=1; then sdmc:/config/OmniRec/probe-ovl.txt turns
 * it on (and probe-blend.txt the VIC blend card, video_capture.cpp).
 */
#pragma once
#include <stratosphere.hpp>
#include <atomic>

#ifndef SFT_OVL_PROBE
#define SFT_OVL_PROBE 0
#endif

namespace ams::mitm::applet {

    void OvlProbeStart();

}
