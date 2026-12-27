#pragma once
// C can outlive A and B when HOME holds a HID session. Bump the ABI when the
// HUD packets, mapping commands, boot token or wake handshake change.
#define OMNI_LAUNCH_ABI 0x4f520002u
#define OMNI_LAUNCH_SERVICE "omrec:c"
