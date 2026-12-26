#pragma once
// B can outlive A when HOME holds a HID session. Bump the ABI when the
// HUD packets, mapping commands, boot token or wake handshake change.
#define OMNI_LAUNCH_ABI 0x4f520001u
#define OMNI_LAUNCH_SERVICE "omrec:b"
