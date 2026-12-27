#pragma once
// Called only before starting the core, with SM and pm:dmnt initialized.
// A parked OmniRec core legitimately owns vi:u after the runtime switch is off.
#define FRAME_TAP_CORE 0x0100000000000C20ull
#define FRAME_TAP_LAUNCHER 0x0100000000000C21ull
enum CaptureOwner { CaptureFree, CaptureFrameTap, CaptureOther };
static inline enum CaptureOwner captureOwner(bool frameTapProcess) {
    if(frameTapProcess) return CaptureFrameTap;
    u8 present=0;
    const SmServiceName tap=smEncodeName("sftap");
    if(R_SUCCEEDED(tipcDispatchInOut(smGetServiceSessionTipc(),65100,tap,present)) && (present&1))
        return CaptureFrameTap;
    const SmServiceName vi=smEncodeName("vi:u");
    if(R_SUCCEEDED(tipcDispatchInOut(smGetServiceSessionTipc(),65004,vi,present)) && (present&1))
        return CaptureOther;
    return CaptureFree;
}
