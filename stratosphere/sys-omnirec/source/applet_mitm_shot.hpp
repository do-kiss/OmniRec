#pragma once
#include <stratosphere.hpp>
#include <atomic>

namespace ams::mitm::applet {
    void StartRecordingInput();
    void NotifyCaptureIssue(const char *text);
    bool HomeButtonRecent(u32 within_ms);
}
