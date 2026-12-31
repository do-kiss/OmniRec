#pragma once
#include <stdint.h>
// C can outlive A and B when HOME holds a HID session. Bump the ABI when the
// HUD packets, mapping commands, boot token or wake handshake break compatibility.
#define OMNI_LAUNCH_ABI 0x4f520002u
#define OMNI_LAUNCH_SERVICE "omrec:c"

// The resident launcher may still be drawing HUD packets from a newer core.
// Encode pause as the original frozen timer on the wire. Bit 35, just above
// the three-bit slot, is ignored by older launchers. On save packets the
// same bit retains the outgoing capsule colour. Keep menu scenes local.
#define OMNI_HUD_PAUSED (1ULL << 35)
static inline uint64_t omniHudEncode(uint32_t scene) {
    return (scene&15u)==3u ? ((scene&~15u)|1u)|OMNI_HUD_PAUSED : scene;
}
static inline uint32_t omniHudDecode(uint64_t packet) {
    const uint32_t scene=(uint32_t)packet;
    return (packet&OMNI_HUD_PAUSED) && (scene&15u)==1u ? (scene&~15u)|3u : scene;
}
