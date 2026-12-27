#include "hooks.hpp"
#include "launcher_protocol.h"
#include "drain.hpp"
#include "../../../mapping_result.h"
#include "applet_mitm_uvc.hpp"
#include "applet_mitm_net.hpp"
#include "applet_mitm_control.hpp"
#include "applet_mitm_donor.hpp"
#include <cstdio>
#include "applet_mitm_nv.hpp"
#include "applet_mitm_log.hpp"
#include "applet_mitm_shot.hpp"
#include "applet_mitm_audio.hpp"
#include "stream_volume.hpp"
#include "applet_mitm_uisource.hpp"
#include "applet_mitm_overlay.hpp"

namespace ams::mitm::applet {

    namespace {

        constexpr const char OffDir[]  = "sdmc:/config/OmniRec";
        constexpr const char ExclFile[] = "sdmc:/config/OmniRec/excluded.txt";

        /* the never-attach list: program ids, one per line in hex */
        constexpr size_t MaxExcluded = 64;
        constinit os::SdkMutex g_excl_lock;
        constinit u64 g_excl[MaxExcluded] = {};
        constinit size_t g_excl_n = 0;

        void SaveExcludedLocked() {
            char buf[MaxExcluded * 17 + 1];
            size_t n = 0;
            for (size_t i = 0; i < g_excl_n; ++i) { n += std::snprintf(buf + n, sizeof(buf) - n, "%016llx\n", static_cast<unsigned long long>(g_excl[i])); }
            static_cast<void>(fs::DeleteFile(ExclFile));
            if (n == 0) { return; }
            static_cast<void>(fs::CreateDirectory(OffDir));
            if (R_FAILED(fs::CreateFile(ExclFile, static_cast<s64>(n)))) { return; }
            fs::FileHandle f;
            if (R_FAILED(fs::OpenFile(std::addressof(f), ExclFile, fs::OpenMode_Write))) { return; }
            static_cast<void>(fs::WriteFile(f, 0, buf, n, fs::WriteOption::Flush));
            fs::CloseFile(f);
        }

        class StreamControl {
            public:
                Result AttachController(sf::Out<u32> out,u32 abi) {
                    if(abi==OMNI_LAUNCH_ABI) drain::reconnectable=true;
                    out.SetValue(OMNI_LAUNCH_ABI);
                    R_SUCCEED();
                }
                Result Background(sf::Out<u32> out, u32 enable) {
                    out.SetValue(::omnirec::setBackground(enable));
                    R_SUCCEED();
                }
                u32 mappingBusy=0,cacheHits=0,cacheHidden=0;
                Result CaptureMapping(sf::Out<u32> out,u64 pad) {
                    bool cached=false;
                    const auto result=::omnirec::captureMapping(pad,cached);
                    if(cached) {
                        ++cacheHits;
                        if(result==MappingCaptureOnly) ++cacheHidden;
                    }
                    if(result==MappingBusy) ++mappingBusy;
                    out.SetValue(result);
                    R_SUCCEED();
                }
                Result ProbeCounts(u64 ready,u64 status,u64 opens,u64 per,u64 any,u64 lastPer,u64 lastAny,u64 result,u64 boot) {
                    constexpr const char *reasons[]={"unavailable","capture-only","inactive","busy","read-error","unsupported","unowned","other-mapping","not-custom","disconnected"};
                    const unsigned last=unsigned(result);
                    static bool reported=false;
                    if(!reported) {
                        reported=true;
                        const unsigned loaded=boot&255,first=(boot>>8)&255;
                        LogLine("mapping-boot: preload=%s queries=%u hidden=%u first=%s",
                            loaded<std::size(reasons)?reasons[loaded]:"unknown",unsigned(boot>>16)&0xffffff,
                            unsigned(boot>>40),first<std::size(reasons)?reasons[first]:"unknown");
                    }
                    LogLine("mapping-probe: ready_ms=%llu rc=0x%x HOME_at_ready=%u opens=%u 1271=%u last_ms=%llu 1272=%u last_ms=%llu hidden=%u busy_total=%u cache_hits=%u cache_hidden=%u last=%s",
                        (unsigned long long)ready,unsigned(status),unsigned(status>>32),unsigned(opens),
                        unsigned(per),(unsigned long long)lastPer,unsigned(any),(unsigned long long)lastAny,unsigned(result>>32),mappingBusy,cacheHits,cacheHidden,last<std::size(reasons)?reasons[last]:"unknown");
                    R_SUCCEED();
                }
                Result MenuPixels(u32 right,const sf::InBuffer &pixels) {
                    if(::omnirec::wantsMenuFrame() && right<=1)
                        SubmitMenuPlane(pixels.GetPointer(),pixels.GetSize(),right!=0);
                    R_SUCCEED();
                }
                Result OpeningMenu(u32 opening) {
                    ::omnirec::openingMenu(opening!=0);
                    R_SUCCEED();
                }
                Result MenuPacket(sf::Out<u32> out) {
                    out.SetValue(::omnirec::menuPacket());
                    R_SUCCEED();
                }
                Result ConnectOverlay(sf::Out<u64> out, u64 combos) {
                    out.SetValue(::omnirec::connectOverlay(combos));
                    R_SUCCEED();
                }
                Result RecordInfo(sf::Out<::omnirec::Info> out) {
                    out.SetValue(::omnirec::snapshot());
                    R_SUCCEED();
                }
                Result ReportGuard(u32 result,u32 address,u32 stage) {
                    static constexpr const char *steps[]={"unknown","service","transfer","init","nvmap","create",
                        "alloc","attributes","get_id","vic","syncpoint","bind","timeout","map"};
                    LogLine("capture: early VIC guard stage=%s rc=%#x address=%#x held=%u",
                            steps[stage<=13?stage:0],result,address,unsigned(!result && !address));
                    R_SUCCEED();
                }
                Result SessionRequest(sf::Out<u32> out) {
                    out.SetValue(::omnirec::sessionEnabled() ? DonorRequest() : 0);
                    R_SUCCEED();
                }
                Result Shutdown() {
                    // ovl-sysmodules checks for PID exit. A busy session stays up.
                    ::omnirec::setBackground(0);
                    R_SUCCEED();
                }
                Result Controller(sf::Out<u32> out) {
                    out.SetValue(::omnirec::controllerState());
                    R_SUCCEED();
                }
                Result MenuAction(u32 command) {
                    if(command==3) CloseMenuPlane();
                    ::omnirec::menuAction(command);
                    R_SUCCEED();
                }
                Result SaveShown() {
                    ::omnirec::saveShown();
                    R_SUCCEED();
                }
                Result DotClosed() {
                    ::omnirec::dotClosed();
                    R_SUCCEED();
                }
                Result HudPacket(sf::Out<u64> out) {
                    out.SetValue(::omnirec::hudPacket());
                    R_SUCCEED();
                }
                Result DotState(sf::Out<u32> out) {
                    out.SetValue(::omnirec::dotState());
                    R_SUCCEED();
                }
                Result RecordSettings(sf::Out<u32> out, u64 raw) {
                    out.SetValue(::omnirec::configure(raw));
                    R_SUCCEED();
                }
                Result GetStatus(sf::Out<StreamStatus> out) {
                    StreamStatus st = {};
                    st.version      = 4;
                    st.reserved3    = (g_uvc_mode ? 1u : 0u) | (g_net_armed ? 2u : 0u) | (NetClientPresent() ? 4u : 0u) | (g_uvc_raw ? 8u : 0u) | (g_ui_stream_armed ? 16u : 0u) | (OverlaysArmed() ? 32u : 0u)
                        | (HeadroomNeeded() ? kReserved3NeedHeadroom : 0u);
                    st.reserved     = (g_audio_enabled.load(std::memory_order_relaxed) ? 0x100u : 0u) | g_audio_state.load(std::memory_order_relaxed);   /* v4: audio */
                    st.state        = g_live_state.load(std::memory_order_relaxed);
                    st.enabled      = g_stream_enabled.load(std::memory_order_relaxed) ? 1 : 0;
                    st.width        = g_live_w.load(std::memory_order_relaxed);
                    st.height       = g_live_h.load(std::memory_order_relaxed);
                    st.fps_x10      = g_live_fps_x10.load(std::memory_order_relaxed);
                    st.game_fps_x10 = g_live_game_fps_x10.load(std::memory_order_relaxed);
                    st.sessions     = g_live_sessions.load(std::memory_order_relaxed);
                    st.app_tid      = g_app_tid.load(std::memory_order_relaxed);
                    st.app_excluded = g_app_excluded.load(std::memory_order_relaxed) ? 1 : 0;
                    out.SetValue(st);
                    R_SUCCEED();
                }

                Result SetEnabled(u8 on) {
                    g_stream_enabled.store(on != 0, std::memory_order_relaxed);
                    R_SUCCEED();
                }

                Result SetScreenOff(u8 on) {
                    SetScreenOffNow(on != 0);
                    LogLine("omrec: screen off while streaming %s (overlay)", on ? "ON" : "OFF");
                    R_SUCCEED();
                }

                Result SetStreamVolume(u32 percent) {
                    g_stream_volume.store(sft::volume::Normalize(percent), std::memory_order_relaxed);
                    R_SUCCEED();
                }

                Result ReloadConfig() {
                    ReloadReleaseConfig();
                    LoadExcluded();
                    R_SUCCEED();
                }

                /* v0.7.10: the memory donor (applet_mitm_donor.hpp) */
                Result Donate2(OmniLoan loan,sf::CopyHandle &&tmem,sf::CopyHandle &&nv_tmem) {
                    if(DonorAccept(loan.request,loan.size,tmem.GetOsHandle(),loan.nv_size,nv_tmem.GetOsHandle())) {
                        tmem.Detach();
                        nv_tmem.Detach();
                    } else {
                        // Fail this request promptly. DonorFailed ignores stale tokens.
                        DonorFailed(loan.request,MAKERESULT(Module_Libnx,LibnxError_BadInput));
                    }
                    R_SUCCEED();
                }
                Result DonateFailed(u32 request,u32 rc) {
                    DonorFailed(request,rc);
                    R_SUCCEED();
                }
                Result GetDonorCap(sf::Out<u32> out_mb) {
                    /* While NeedHeadroom is set, this is the MB we asked SwitchU for
                     * (not shot_fails - overlay/app show that as screenshot failures). */
                    out_mb.SetValue(HeadroomNeeded() ? HeadroomNeedMb() : DonorCapMb());
                    R_SUCCEED();
                }
                Result AckHeadroom(u32 free_kb) {
                    HeadroomAck(free_kb);
                    R_SUCCEED();
                }
                Result SetAppExcluded(u64 program_id, u8 excluded) {
                    SetExcluded(program_id, excluded != 0);
                    R_SUCCEED();
                }
        };
        static_assert(IsIStreamControl<StreamControl>);

        using ControlServerOptions = sf::hipc::DefaultServerManagerOptions;
        constexpr sm::ServiceName ControlServiceName = sm::ServiceName::Encode("omrec");
        constexpr size_t ControlMaxSessions = 6;   /* app, overlay, donor, SwitchU */

        sf::hipc::ServerManager<1, ControlServerOptions, ControlMaxSessions> g_control_manager;
        constinit sf::UnmanagedServiceObject<IStreamControl, StreamControl> g_control_object;

        alignas(os::ThreadStackAlignment) constinit u8 g_control_stack[8_KB];   /* v0.7.13: 16, 2 used */
        constinit os::ThreadType g_control_thread;

        void ControlThread(void *) {
            LoopProcessSafely(g_control_manager, "omrec");
        }

    }

    void LoadExcluded() {
        char buf[MaxExcluded * 18];
        size_t len = 0;
        fs::FileHandle f;
        if (R_SUCCEEDED(fs::OpenFile(std::addressof(f), ExclFile, fs::OpenMode_Read))) {
            s64 sz = 0;
            if (R_SUCCEEDED(fs::GetFileSize(std::addressof(sz), f)) && sz > 0) {
                len = static_cast<size_t>(sz) < sizeof(buf) - 1 ? static_cast<size_t>(sz) : sizeof(buf) - 1;
                if (R_FAILED(fs::ReadFile(f, 0, buf, len))) { len = 0; }
            }
            fs::CloseFile(f);
        }
        buf[len] = '\0';
        std::scoped_lock lk(g_excl_lock);
        g_excl_n = 0;
        for (size_t i = 0; i < len && g_excl_n < MaxExcluded; ) {
            u64 v = 0;
            size_t d = 0;
            for (; i < len; ++i, ++d) {
                const char c = buf[i];
                const int h = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
                if (h < 0) { break; }
                v = (v << 4) | static_cast<u64>(h);
            }
            if (d == 16 && v != 0) { g_excl[g_excl_n++] = v; }
            while (i < len && buf[i] != '\n') { ++i; }
            ++i;
        }
        const u64 cur = g_app_tid.load(std::memory_order_relaxed);
        bool ex = false;
        for (size_t k = 0; k < g_excl_n; ++k) { if (g_excl[k] == cur) { ex = true; } }
        g_app_excluded.store(cur != 0 && ex, std::memory_order_relaxed);
        LogLine("omrec: %zu app(s) excluded (never attached)", g_excl_n);
    }

    void SetExcluded(u64 program_id, bool excluded) {
        if (program_id == 0) { return; }
        {
            std::scoped_lock lk(g_excl_lock);
            size_t i = 0;
            while (i < g_excl_n && g_excl[i] != program_id) { ++i; }
            if (excluded && i == g_excl_n && g_excl_n < MaxExcluded) { g_excl[g_excl_n++] = program_id; }
            if (!excluded && i < g_excl_n) { g_excl[i] = g_excl[--g_excl_n]; }
            SaveExcludedLocked();
        }
        if (g_app_tid.load(std::memory_order_relaxed) == program_id) { g_app_excluded.store(excluded, std::memory_order_relaxed); }
        LogLine("omrec: %016llx %s", static_cast<unsigned long long>(program_id), excluded ? "EXCLUDED - never attached" : "streamed again");
    }

    bool IsExcluded(u64 program_id) {
        std::scoped_lock lk(g_excl_lock);
        for (size_t k = 0; k < g_excl_n; ++k) { if (g_excl[k] == program_id) { return true; } }
        return false;
    }

    void StartControlService() {
        const Result r = g_control_manager.RegisterObjectForServer(g_control_object.GetShared(), ControlServiceName, ControlMaxSessions);
        LogLine("omrec: control service rc=0x%x", r.GetValue());
        if (R_FAILED(r)) { return; }
        SFT_ABORT_UNLESS(os::CreateThread(std::addressof(g_control_thread), ControlThread, nullptr,
                                        g_control_stack, sizeof(g_control_stack),
                                        ThreadBasePriority()));
        os::SetThreadNamePointer(std::addressof(g_control_thread), "OmniRec.Control");
        os::StartThread(std::addressof(g_control_thread));
        NoteThread(std::addressof(g_control_thread));
    }

    namespace {
        constinit std::atomic<bool> g_need_headroom{false};
        constinit std::atomic<bool> g_headroom_acked{false};
        constinit std::atomic<u32> g_need_headroom_mb{0};
        constinit std::atomic<u32> g_headroom_free_kb{0};

    }

    bool HeadroomNeeded() {
        return g_need_headroom.load(std::memory_order_relaxed);
    }

    u32 HeadroomNeedMb() {
        return g_need_headroom_mb.load(std::memory_order_relaxed);
    }

    void HeadroomClear() {
        g_need_headroom.store(false, std::memory_order_relaxed);
        g_headroom_acked.store(false, std::memory_order_relaxed);
        g_need_headroom_mb.store(0, std::memory_order_relaxed);
    }

    void HeadroomAck(u32 free_kb) {
        g_headroom_free_kb.store(free_kb, std::memory_order_relaxed);
        g_headroom_acked.store(true, std::memory_order_release);
        LogLine("omrec: SwitchU AckHeadroom free=%u KB", free_kb);
    }

    void HeadroomAskAndWait(u32 need_mb, u32 timeout_ms) {
        if (need_mb == 0) { need_mb = 30; }
        g_headroom_acked.store(false, std::memory_order_relaxed);
        g_need_headroom_mb.store(need_mb, std::memory_order_relaxed);
        g_need_headroom.store(true, std::memory_order_release);
        LogLine("omrec: NeedHeadroom %u MB - waiting up to %u ms for SwitchU", need_mb, timeout_ms);

        const u32 step = 50;
        u32 waited = 0;
        while (waited < timeout_ms) {
            if (g_headroom_acked.load(std::memory_order_acquire)) {
                LogLine("omrec: NeedHeadroom acknowledged after %u ms (free=%u KB)",
                        waited, g_headroom_free_kb.load(std::memory_order_relaxed));
                break;
            }
            os::SleepThread(TimeSpan::FromMilliSeconds(step));
            waited += step;
        }
        if (waited >= timeout_ms) {
            LogLine("omrec: NeedHeadroom timed out after %u ms (no ACK)", timeout_ms);
        }
        /* Keep the bit set until remount finishes / caller HeadroomClear - so late
         * SwitchU polls still reclaim. Caller must clear if not launching. */
    }

}
