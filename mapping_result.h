#pragma once
enum MappingResult {
    MappingUnavailable, MappingCaptureOnly, MappingInactive, MappingBusy,
    MappingReadError, MappingUnsupported, MappingUnowned, MappingOther,
    MappingNotCustom, MappingDisconnected
};
