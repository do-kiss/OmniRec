#pragma once
#include <stratosphere.hpp>
#include <atomic>

namespace ams::mitm::applet {
    void StartRecordingInput();
    void NotifyCaptureIssue(const char *text);
    u64 HomeButtonTick();
    void ConsumeHomeButton();
    bool HomeButtonRecent(u32 within_ms);
}
