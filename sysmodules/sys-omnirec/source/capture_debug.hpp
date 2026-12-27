#pragma once
#include <atomic>
#include <cstdint>

namespace omnirec {
// Count only direct capture handles owned by this process. dmnt loans
// have their own lifetime and are never closed by the recorder.
struct CaptureDebug {
    std::atomic<unsigned> live{}, peak{}, samples{}, mainFailures{}, auxFailures{}, lastError{}, reused{};

    void begin() {
        peak = live.load();
        samples = mainFailures = auxFailures = lastError = reused = 0;
    }
    void acquired(bool auxiliary = false) {
        const unsigned count = ++live;
        auto prior = peak.load();
        while (prior < count && !peak.compare_exchange_weak(prior, count)) {}
        if (auxiliary) ++samples;
    }
    void released() { --live; }
    void failed(unsigned rc, bool auxiliary = false) {
        ++(auxiliary ? auxFailures : mainFailures);
        lastError = rc;
    }
};
inline constinit CaptureDebug captureDebug{};

// Do not re-read an unchanged submission. Retry on a new buffer set,
// a missing published frame, or an empty probe awaiting geometry detection.
constexpr bool needsTeslaRead(uint64_t present, uint64_t sampled, bool published,
                              bool geometryChanged, bool empty) {
    return present != sampled || !published || geometryChanged || empty;
}

struct LayerPoll {
    bool bar, panels;
    constexpr LayerPoll(unsigned tick, bool volume, bool quick, bool power, bool panelOpen)
        : bar(volume && tick % 10 == 0),
          panels((quick || power) && tick % (panelOpen ? 5 : 10) == 0) {}
    constexpr bool needed() const { return bar || panels; }
};
}
