#include "audio_fallback.hpp"
#include "applet_mitm_net.hpp"
#include "dock_audio_mix.hpp"
#include "applet_mitm_audio.hpp"
#include "audio_downmix.hpp"
#include "applet_mitm_sm.hpp"
#include "applet_mitm_log.hpp"
#include "applet_mitm_service.hpp"
#include "applet_mitm_nv.hpp"
#include "applet_mitm_donor.hpp"
#include "stream_volume.hpp"

namespace ams::mitm::applet {

    constinit std::atomic<u64> g_audio_present_pid{0};
    constinit std::atomic<bool> g_audio_enabled{false};
    constinit std::atomic<bool> g_audio_active{false};
    constinit std::atomic<u32> g_stream_volume{100};
    constinit std::atomic<u32>  g_audio_state{0};

    namespace {

        /* grc:d replies 2212-0500 to a transfer when the continuous recorder
         * has not been started. grcdBegin may run only ONCE per boot - a second
         * call asserts inside grc - so, as SysDVR does, it is called only after
         * that reply, and at most once from this process. */
        constexpr u32 GrcdNotInitialized = 0x3E8D4;
        constinit bool g_begin_called = false;

        /* one reader, one taker: a single-producer single-consumer byte ring */
        constexpr size_t RingSize = AudioRingBytes;   /* ~340 ms of 48 kHz stereo s16 */
        constinit std::atomic<u8 *> g_ring{nullptr};   /* while a stream runs */
        constinit std::atomic<u32> g_ring_users{0};    /* Push inside it */
        constinit std::atomic<size_t> g_head{0};      /* written by the reader */
        constinit std::atomic<size_t> g_tail{0};      /* written by the taker */

        constexpr size_t ChunkSize = 0x1000;          /* what the official software asks for */
        alignas(0x1000) constinit u8 g_chunk[ChunkSize];

        alignas(os::ThreadStackAlignment) constinit u8 g_audio_stack[8_KB];   /* v0.7.13: 16, 3 used */
        constinit os::ThreadType g_audio_thread;

        /* v0.7.17: two producers now (grc:d, the final output recorder), one at a time */
        constinit std::atomic_flag g_push_lock = ATOMIC_FLAG_INIT;
        constinit std::atomic<u64> g_grc_data_ns{0};      /* grc:d's last sound */
        constinit os::EventType g_game_wake, g_home_wake;
        u64 AlbumAudioPid() {
            const u64 pid=g_live_pid.load();
            return pid && pid==g_applet_target_pid.load() ? pid : 0;
        }
        constinit std::atomic<u64> g_rec_sound_ns{0};     /* v0.7.17: the recorder's last non-silent buffer */
        constinit std::atomic<u64> g_audout_ns{0};        /* v0.7.17: audout PCM last went into the ring */
        constinit std::atomic<bool> g_home_running{false}; /* v0.7.22: the HOME menu's recorder has the ring */

        // The consumer also takes this lock: concurrent sources can add to
        // already queued PCM, so copying it must be mutually exclusive.
        struct RingLock {
            RingLock(){while(g_push_lock.test_and_set(std::memory_order_acquire))os::SleepThread(TimeSpan::FromMicroSeconds(50));}
            ~RingLock(){g_push_lock.clear(std::memory_order_release);}
        };
        u64 g_mix_anchor_ns=0;
        size_t g_mix_anchor_pos=0;
        u64 g_mix_generation=1;
        bool g_last_was_audout=false; // all four fields under RingLock

        omnirec::audio::SilenceProbe probe{};
        enum GameSource { Native, Mix, Direct, Sources };
        omnirec::audio::InputHealth health[Sources]{};
        unsigned audibleChanges[Sources]{};
        GameSource audibleSource=Sources;
        void accepted(GameSource source,size_t bytes,bool audible) {
            health[source].used+=bytes/4;
            if(audible && source!=audibleSource) {
                if(audibleSource!=Sources) ++audibleChanges[source];
                audibleSource=source;
            }
        }
        u64 pcmEnd=0;
        unsigned probes=0, switches=0;
        bool hasSound(const u8 *p,size_t n) {
            for(size_t i=0;i<n;++i) if(p[i]) return true;
            return false;
        }
        void Push(const u8 *p, size_t n, bool fallback=false,bool native=false) {
            while (g_push_lock.test_and_set(std::memory_order_acquire)) { os::SleepThread(TimeSpan::FromMicroSeconds(50)); }
            ON_SCOPE_EXIT { g_push_lock.clear(std::memory_order_release); };
            g_ring_users.fetch_add(1);
            ON_SCOPE_EXIT { g_ring_users.fetch_sub(1); };
            u8 *const ring = g_ring.load();
            if (ring == nullptr) { return; }
            const u64 now=armTicksToNs(armGetSystemTick());
            const bool audible=(native || fallback) && hasSound(p,n);
            if(native) {
                if(g_home_running || g_ui_session_active || AlbumAudioPid()) return;
                const bool prior=probe.probing;
                health[Native].observe(now,n,audible);
                const bool use=probe.primary(now,audible);
                if(probe.probing && !prior) ++probes;
                g_grc_data_ns.store(probe.probing?0:now);
                if(!use) return;
            }
            // A native packet may have arrived while audrec waited for the ring.
            if (fallback && (g_home_running.load() ||
                omnirec::audio::nativeReady(armTicksToNs(armGetSystemTick()),g_grc_data_ns.load()))) return;
            if(fallback) {
                if(g_ui_session_active || AlbumAudioPid()) return;
                health[Mix].observe(now,n,audible);
                // Allow direct output to be sampled on sustained mix silence.
                // Do not abandon the mix until direct sound was actually accepted.
                g_rec_sound_ns.store(health[Mix].prefer(now)?now:0);
                if(!audible && omnirec::audio::recent(now,g_audout_ns.load(),60000000)) return;
                const auto previous=probe.alternate;
                if(!probe.fallback(now,audible)) return;
                if(probe.alternate!=previous && !omnirec::audio::recent(now,previous,100000000)) ++switches;
            }
            size_t head = g_head.load(std::memory_order_relaxed);
            const size_t tail = g_tail.load(std::memory_order_acquire);
            if (n > RingSize - 4) { return; }
            /* full: this chunk would overwrite unread sound - drop it, the
             * stream thread is behind (or not taking) */
            if (head - tail + n > RingSize) { return; }
            for (size_t i = 0; i < n; ) {
                const size_t at = (head + i) % RingSize;
                const size_t k = (RingSize - at) < (n - i) ? (RingSize - at) : (n - i);
                std::memcpy(ring + at, p + i, k);
                i += k;
            }
            if(native || fallback) accepted(native?Native:Mix,n,audible);
            pcmEnd=now/1000;
            g_head.store(head + n, std::memory_order_release);
            g_last_was_audout=false;
        }

        void MixPush(const u8 *pcm,size_t bytes,size_t &cursor) {
            RingLock lock;
            g_ring_users.fetch_add(1);
            ON_SCOPE_EXIT{g_ring_users.fetch_sub(1);};
            u8 *ring=g_ring.load();
            if(!ring)return;
            size_t head=g_head.load(std::memory_order_relaxed);
            const auto now=armTicksToNs(armGetSystemTick());
            if(g_ui_session_active || AlbumAudioPid() || g_home_running) return;
            const bool audible=hasSound(pcm,bytes);
            health[Direct].observe(now,bytes,audible);
            if(health[Mix].prefer(now) || omnirec::audio::nativeReady(now,g_grc_data_ns.load())) return;
            if(!audible && !omnirec::audio::recent(now,g_audout_ns.load(),60000000)) return;
            auto candidate=probe;
            if(!candidate.fallback(now,audible)) return;
            const size_t oldHead=head;
            const auto mixed=sft::mix::Mix(ring,RingSize,g_tail.load(std::memory_order_relaxed),head,cursor,pcm,bytes);
            if(!mixed.accepted) return;
            if(candidate.alternate!=probe.alternate && !omnirec::audio::recent(now,probe.alternate,100000000)) ++switches;
            probe=candidate;
            if(audible) g_audout_ns.store(now);
            accepted(Direct,mixed.accepted,audible);
            if(head>oldHead) pcmEnd=now/1000;
            g_head.store(head,std::memory_order_release);
        }

        ::Result Transfer(::Service *srv, u32 *size) {
            struct { u32 num_frames; u32 data_size; u64 start_timestamp; } out = {};
            const u32 stream = 1;   /* GrcStream_Audio */
            const ::Result rc = serviceDispatchInOut(srv, 2, stream, out,
                .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
                .buffers = { { g_chunk, ChunkSize } },
            );
            *size = R_SUCCEEDED(rc) ? out.data_size : 0;
            return rc;
        }

        void AudioThread(void *) {
            ::Service srv = {};
            bool open = false;
            u32 errors = 0, attempts = 0;
            for (;;) {
                if (!g_audio_enabled.load(std::memory_order_relaxed)) {
                    os::SleepThread(TimeSpan::FromMilliSeconds(300));
                    continue;
                }
                /* v0.7.20 (#57, #67): grc:d is begun only once a viewer has
                 * connected this boot. Begin starts grc's remote recorder
                 * (its IpcRemoteVideoServer), which then works through every
                 * game; players with no viewer saw stutters that went away
                 * with the module off. There is no end, so once begun it is
                 * read as before. */
                if (!g_begin_called) {
                    const u32 st = g_live_state.load(std::memory_order_relaxed);
                    if (st != LiveState_WaitGame && st != LiveState_Streaming) {
                        os::SleepThread(TimeSpan::FromMilliSeconds(300));
                        continue;
                    }
                }
                if (!open) {
                    ::Result rc;
                    {
                        SmUse sm_grc;
                        if(!sm_grc.ok()) {
                            // Do not dispatch on an invalid SM session under applet pressure.
                            os::SleepThread(TimeSpan::FromMilliSeconds(omnirec::audio::retryMs(++attempts)));
                            continue;
                        }
                        rc = smGetService(&srv, "grc:d");
                    }
                    if (R_FAILED(rc)) {
                        g_audio_state.store(2, std::memory_order_relaxed);
                        const auto delay=omnirec::audio::retryMs(++attempts);
                        if(attempts<=3 || attempts%12==0)
                            LogLine("audio: grc:d open rc=0x%x retry_ms=%u fallback eligible",rc,delay);
                        os::SleepThread(TimeSpan::FromMilliSeconds(delay));
                        continue;
                    }
                    attempts=0;
                    open = true;
                    LogLine("audio: grc:d open");
                }
                u32 n = 0;
                ::Result rc = Transfer(&srv, &n);    /* blocks until the recorder has sound */
                if (rc == GrcdNotInitialized) {
                    if (g_begin_called) { os::SleepThread(TimeSpan::FromSeconds(1)); continue; }
                    g_begin_called = true;
                    rc = serviceDispatch(&srv, 1);    /* Begin: once per boot, never twice */
                    LogLine("audio: grc:d Begin rc=0x%x", rc);
                    if (R_FAILED(rc)) {
                        g_audio_state.store(3, std::memory_order_relaxed);
                        LogLine("audio: grc:d Begin failed, using fallback");
                        for (;;) { os::SleepThread(TimeSpan::FromSeconds(3600)); }
                    }
                    continue;
                }
                if (R_FAILED(rc)) {
                    /* the game went away, or its recording is disabled */
                    if (++errors <= 5 || errors % 100 == 0) { LogLine("audio: transfer rc=0x%x (%u)", rc, errors); }
                    if(errors==1) WakeGameAudio();
                    if(errors>=5) {
                        serviceClose(&srv);
                        open=false;
                        errors=0;
                        os::SleepThread(TimeSpan::FromMilliSeconds(1000));
                    } else os::SleepThread(TimeSpan::FromMilliSeconds(200));
                    continue;
                }
                errors=0;
                g_begin_called = true;   /* begun - here or earlier this boot - so it is drained from now on */
                if (g_audio_state.load(std::memory_order_relaxed) != 1) {
                    g_audio_state.store(1, std::memory_order_relaxed);
                    LogLine("audio: game audio flowing (%u B chunks)", n);
                }
                /* read continuously (so a stream starts with current sound);
                 * keep it only while a stream runs */
                if(n && n<=ChunkSize) {
                    if(g_audio_active.load()) Push(g_chunk,n & ~3u,false,true);
                    else g_grc_data_ns.store(armTicksToNs(armGetSystemTick()));
                }
            }
        }

        /* ---- v0.7.17: sound for homebrew ----------------------------------
         * grc:d records a game only once it set up recording itself (nn::oe;
         * libnx's appletInitializeGamePlayRecording, which homebrew does not
         * call): for gen1recomp, PokeMMO, Paperboat, Dusklight its transfer
         * blocks forever. The final output recorder (audrec:u) carries the
         * application mix whatever the game set up - sound2/v0.7.2 found it
         * recording games at 48 kHz stereo s16 in real time (only a game
         * that blocks recording, Smash, was silent in it; the HOME menu is
         * exact zeros). Warm up only for a requested recording while the
         * game draws and native PCM is absent. HOME has its own recorder. */
        constexpr size_t RecCount = 4;
        constexpr size_t RecSize  = 0x1000;   /* 1024 frames, ~21 ms - grc:d's chunk */
        alignas(0x1000) constinit u8 g_rec_bufs[RecCount][RecSize];

        /* nn::audio::FinalOutputRecorderBuffer */
        struct RecBuffer {
            u64 released_ns;
            u64 next_buffer_ptr;
            u64 sample_buffer_ptr;
            u64 sample_buffer_capacity;
            u64 data_size;
            u64 data_offset;
        };
        constinit RecBuffer g_recbuf[RecCount] = {};

        alignas(os::ThreadStackAlignment) constinit u8 g_rec_stack[8_KB];   /* a multiple of 4 KB - os::CreateThread aborts on 6 KB (the boot loop of the first build) */
        constinit os::ThreadType g_rec_thread;

        /* v0.7.22: the HOME menu's recorder (HomeThread) has buffers of its own */
        alignas(0x1000) constinit u8 g_home_bufs[RecCount][RecSize];
        constinit RecBuffer g_home_recbuf[RecCount] = {};
        alignas(os::ThreadStackAlignment) constinit u8 g_home_stack[8_KB];
        constinit os::ThreadType g_home_thread;

        /* one recorder's buffers: the PCM and the descriptors handed to audrec */
        struct RecSet {
            RecBuffer *desc;
            u8 (*pcm)[RecSize];
        };
        constexpr RecSet GameRec = { g_recbuf, g_rec_bufs };
        constexpr RecSet HomeRec = { g_home_recbuf, g_home_bufs };

        ::Result RecAppend(::Service *srv, const RecSet &set, size_t i) {
            set.desc[i] = {};
            set.desc[i].sample_buffer_ptr = reinterpret_cast<u64>(set.pcm[i]);
            set.desc[i].sample_buffer_capacity = RecSize;
            set.desc[i].data_size = RecSize;
            const u64 client = reinterpret_cast<u64>(std::addressof(set.desc[i]));
            return serviceDispatchIn(srv, 8, client,
                .buffer_attrs = { SfBufferAttr_HipcAutoSelect | SfBufferAttr_In },
                .buffers = { { std::addressof(set.desc[i]), sizeof(RecBuffer) } },
            );
        }

        /* hands each buffer the recorder has released to f(pcm, bytes), then
         * gives it back; false if the recorder failed */
        template<typename F>
        bool RecRelease(::Service *srv, const RecSet &set, F f) {
            u64 ptrs[RecCount] = {};
            struct { u32 count; u32 pad; u64 released; } out = {};
            const ::Result rc = serviceDispatchOut(srv, 9, out,
                .buffer_attrs = { SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out },
                .buffers = { { ptrs, sizeof(ptrs) } },
            );
            if (R_FAILED(rc)) { LogLine("audio: recorder buffers rc=0x%x - stopping it", rc); return false; }
            for (u32 k = 0; k < out.count && k < RecCount; ++k) {
                size_t i = RecCount;
                for (size_t j = 0; j < RecCount; ++j) { if (ptrs[k] == reinterpret_cast<u64>(std::addressof(set.desc[j]))) { i = j; } }
                if (i == RecCount) { continue; }
                const u64 d = set.desc[i].data_size;
                f(set.pcm[i], (d != 0 && d <= RecSize) ? static_cast<size_t>(d) : RecSize);
                static_cast<void>(RecAppend(srv, set, i));
            }
            return true;
        }

        u32 Peak(const u8 *pcm, size_t n) {
            const s16 *smp = reinterpret_cast<const s16 *>(pcm);
            u32 peak = 0;
            for (size_t q = 0; q < n / 2; ++q) { const u32 a = static_cast<u32>(smp[q] < 0 ? -static_cast<s32>(smp[q]) : smp[q]); if (a > peak) { peak = a; } }
            return peak;
        }

        /* aruid 0: the application's mix; a process id: that applet's (v0.7.22) */
        bool RecOpen(::Service *srv, ::Event *ev, const RecSet &set, u64 aruid) {
            ::Service mgr = {};
            ::Result rc = 0;
            {
                SmUse sm;
                rc = smGetService(&mgr, "audrec:u");
            }
            if (R_FAILED(rc)) { LogLine("audio: audrec:u unavailable rc=0x%x - no recorder sound", rc); return false; }
            const struct { u32 sample_rate; u32 channel_count; u64 aruid; } in = { 48000, 2, aruid };
            struct { u32 sample_rate; u32 channel_count; u32 sample_format; u32 state; } out = {};
            rc = serviceDispatchInOut(&mgr, 0, in, out,
                .in_num_handles = 1,
                .in_handles = { CUR_PROCESS_HANDLE },
                .out_num_objects = 1,
                .out_objects = srv,
            );
            serviceClose(&mgr);
            if (R_FAILED(rc)) { LogLine("audio: the final output recorder (aruid %llu) did not open rc=0x%x", static_cast<unsigned long long>(aruid), rc); return false; }
            LogLine("audio: final output recorder (aruid %llu): %u Hz, %u channels, format %u", static_cast<unsigned long long>(aruid), out.sample_rate, out.channel_count, out.sample_format);
            if (out.sample_rate != 48000 || out.channel_count != 2) {
                LogLine("audio: the final output recorder gives %u Hz, %u channels, format %u - not the stream's 48 kHz stereo s16", out.sample_rate, out.channel_count, out.sample_format);
                serviceClose(srv);
                return false;
            }
            Handle h = INVALID_HANDLE;
            rc = serviceDispatch(srv, 4, .out_handle_attrs = { SfOutHandleAttr_HipcCopy }, .out_handles = &h);
            if (R_FAILED(rc)) { LogLine("audio: recorder event rc=0x%x", rc); serviceClose(srv); return false; }
            eventLoadRemote(ev, h, true);
            for (size_t i = 0; i < RecCount; ++i) { static_cast<void>(RecAppend(srv, set, i)); }
            rc = serviceDispatch(srv, 1);
            if (R_FAILED(rc)) { LogLine("audio: recorder start rc=0x%x", rc); eventClose(ev); serviceClose(srv); return false; }
            return true;
        }

        /* a volume in thousandths: no %f here (no newlib heap - sound1 stopped the console) */
        int Milli(float v) { return static_cast<int>(v * 1000.0f + (v < 0 ? -0.5f : 0.5f)); }

        /* v0.7.17: the game's record volume (aud:a 8; 9 sets it - float, pad,
         * aruid, fade: sound2's layout 0). The recorder hears a process only
         * as loud as that; am sets it per game. PokeMMO stayed silent in the
         * recorder while three other homebrew were heard. */
        void RecVolume(u64 pid) {
            ::Service aud = {};
            ::Result rc = 0;
            {
                SmUse sm;
                rc = smGetService(&aud, "aud:a");
            }
            if (R_FAILED(rc)) { LogLine("audio: aud:a unavailable rc=0x%x", rc); return; }
            float rec = -1.0f, master = -1.0f;
            const ::Result r1 = serviceDispatchInOut(&aud, 8, pid, rec);
            const ::Result r2 = serviceDispatchInOut(&aud, 4, pid, master);
            LogLine("audio: the game's record volume %d/1000 (rc=0x%x), master volume %d/1000 (rc=0x%x)", Milli(rec), r1, Milli(master), r2);
            if (R_SUCCEEDED(r1) && rec < 0.999f) {
                const struct { float vol; u32 pad; u64 aruid; u64 fade; } in = { 1.0f, 0, pid, 0 };
                const ::Result r3 = serviceDispatchIn(&aud, 9, in);
                float now = -1.0f;
                static_cast<void>(serviceDispatchInOut(&aud, 8, pid, now));
                LogLine("audio: record volume raised to full (rc=0x%x) - now %d/1000", r3, Milli(now));
            }
            serviceClose(&aud);
        }

        void RecClose(::Service *srv, ::Event *ev) {
            static_cast<void>(serviceDispatch(srv, 2));
            eventClose(ev);
            serviceClose(srv);
        }

        bool GameWanted(u64 session,u64 app) {
            if (!session || GameAudioSession()!=session || !g_audio_enabled.load() ||
                !g_app_tid.load() || g_app_excluded.load() || g_app_pid.load()!=app) return false;
            return omnirec::audio::eligible(armTicksToNs(armGetSystemTick()),app,g_audio_present_pid.load(),
                armTicksToNs(g_app_present_tick.load()),g_grc_data_ns.load(),
                g_ui_session_active.load() || AlbumAudioPid() || g_home_running.load());
        }

        void RecThread(void *) {
            omnirec::audio::Retry retry;
            for (;;) {
                // Sleep indefinitely when idle. A countdown (including zero) or a new
                // capture ring wakes the worker independently of the native reader.
                if (!GameAudioSession()) os::WaitEvent(std::addressof(g_game_wake));
                else os::TimedWaitEvent(std::addressof(g_game_wake),TimeSpan::FromMilliSeconds(25));
                const u64 session=GameAudioSession(), app=g_app_pid.load();
                if (!retry.ready(session,app,armTicksToNs(armGetSystemTick())) ||
                    !GameWanted(session,app) || SwitchUOpen()) continue;

                ::Service srv = {};
                ::Event ev = {};
                if (!RecOpen(&srv, &ev, GameRec, 0)) {
                    retry.failed(armTicksToNs(armGetSystemTick()));
                    continue;
                }
                LogLine("audio: game mix opened for pid %llu (%s)",static_cast<unsigned long long>(app),
                        g_audio_active.load()?"live":"warming up");
                bool volumeChecked=false;
                unsigned timeouts=0;
                g_audio_state.store(1, std::memory_order_relaxed);
                u64 bytes = 0;
                u32 peak = 0, windows = 0;
                u64 win_t0 = armTicksToNs(armGetSystemTick());
                while (GameWanted(session,app)) {
                    // During countdown, drain and recycle buffers without publishing PCM
                    // or changing the game's record volume. Drop the transition batch too.
                    const bool live=g_audio_active.load();
                    if (live && !volumeChecked) {
                        if (SwitchUOpen() || !GameWanted(session,app)) break;
                        RecVolume(app);
                        volumeChecked=true;
                    }
                    if (R_FAILED(eventWait(&ev, 50000000))) {
                        if (++timeouts<6) continue;
                        retry.failed(armTicksToNs(armGetSystemTick()));
                        break;
                    }
                    timeouts=0;
                    if (!GameWanted(session,app)) break;
                    const bool ok = RecRelease(&srv, GameRec, [&](const u8 *pcm, size_t n) {
                        if (!live || !g_audio_active.load() || session!=GameAudioSession()) return;
                        if (windows < 6) { const u32 p = Peak(pcm, n); if (p > peak) { peak = p; } }
                        bytes += n;
                        Push(pcm,n & ~static_cast<size_t>(3),true);
                    });
                    if (!ok) { retry.failed(armTicksToNs(armGetSystemTick())); break; }
                    if (bytes>=48000*4) retry.failures=0;
                    /* the first minute, every 10 s: is there any sound in it (a
                     * game that blocks recording is silent; a title screen may be too) */
                    if (windows < 6 && armTicksToNs(armGetSystemTick()) - win_t0 >= UINT64_C(10000000000)) {
                        ++windows;
                        LogLine("audio: recorder, %u0 s in: %llu KB so far, loudest sample %u of 32767%s", windows, static_cast<unsigned long long>(bytes >> 10), peak,
                                peak == 0 ? " (silence)" : "");
                        peak = 0;
                        win_t0 = armTicksToNs(armGetSystemTick());
                    }
                }
                g_rec_sound_ns.store(0);
                RecClose(&srv, &ev);
                LogLine("audio: final output recorder closed after %llu KB", static_cast<unsigned long long>(bytes >> 10));
            }
        }

        /* ---- v0.7.22: the HOME menu's sound ---------------------------------
         * The final output recorder records the mix of one applet resource
         * user. sound2 (logs/v0714-sound2) opened it for aruid 0 only - the
         * application - and found the HOME menu exact zeros. Opened with
         * qlaunch's process id as the aruid, it records stock HOME. SwitchU
         * replaces qlaunch's exefs with its daemon and plays music/SFX in the
         * Album takeover (100D): record that process instead when SwitchU's
         * menu is open. Same AudHome thread + HomeRec buffers either way - no
         * extra BSS. While g_ui_session_active, this recorder has the ring. */
        constexpr u64 QlaunchId = UINT64_C(0x0100000000001000);
        constexpr u64 AlbumId   = UINT64_C(0x010000000000100D);

        bool HomeWanted() {
            // Stock HOME sets g_ui_session_active. SwitchU streams as Album/100D
            // (live game path) and never arms that flag — also record while its
            // menu is open or HOME audio stays silent on SwitchU.
            return g_audio_enabled.load(std::memory_order_relaxed) && g_audio_active.load(std::memory_order_relaxed) &&
                   (g_ui_session_active.load(std::memory_order_relaxed) || AlbumAudioPid() || SwitchUOpen());
        }

        /* Prefer SwitchU's menu (100D) when it is the HOME stand-in; else qlaunch. */
        bool ResolveHomePid(os::ProcessId *out, const char **out_who) {
            if (const auto album=AlbumAudioPid()) {
                out->value=album;
                *out_who="Album/hbmenu";
                return true;
            }
            if (SwitchUOpen()) {
                if (R_SUCCEEDED(::ams::pm::dmnt::GetProcessId(out, ncm::ProgramId{AlbumId})) && out->value != 0) {
                    *out_who = "SwitchU's menu";
                    return true;
                }
            }
            if (R_SUCCEEDED(::ams::pm::dmnt::GetProcessId(out, ncm::ProgramId{QlaunchId})) && out->value != 0) {
                *out_who = "qlaunch";
                return true;
            }
            return false;
        }

        void HomeVolumes(u64 pid, const char *who) {
            ::Service aud = {};
            ::Result rc = 0;
            {
                SmUse sm;
                rc = smGetService(&aud, "aud:a");
            }
            if (R_FAILED(rc)) { return; }
            float rec = -1.0f, master = -1.0f;
            const ::Result r1 = serviceDispatchInOut(&aud, 8, pid, rec);
            const ::Result r2 = serviceDispatchInOut(&aud, 4, pid, master);
            serviceClose(&aud);
            LogLine("audio: %s record volume %d/1000 (rc=0x%x), master volume %d/1000 (rc=0x%x)",
                    who, Milli(rec), r1, Milli(master), r2);
        }

        void HomeThread(void *) {
            u32 failures = 0;
            for (;;) {
                os::TimedWaitEvent(std::addressof(g_home_wake),TimeSpan::FromMilliSeconds(200));
                if (!HomeWanted()) continue;
                const auto album=AlbumAudioPid();
                if (!album && failures>=3) continue;
                os::ProcessId pid{0};
                const char *who = "qlaunch";
                if (!ResolveHomePid(std::addressof(pid), std::addressof(who))) {
                    if (++failures >= 3) { LogLine("audio: HOME/SwitchU process id not found - no HOME menu sound this boot"); }
                    os::SleepThread(TimeSpan::FromSeconds(5));
                    continue;
                }
                ::Service srv = {};
                ::Event ev = {};
                if (!RecOpen(&srv, &ev, HomeRec, pid.value)) {
                    if (album) {
                        // An applet can exit before audrec opens. Never penalize HOME for it.
                        LogLine("audio: Album mix unavailable");
                        os::TimedWaitEvent(std::addressof(g_home_wake),TimeSpan::FromMilliSeconds(800));
                        continue;
                    }
                    if (++failures >= 3) { LogLine("audio: the HOME menu's recorder did not open 3 times - no HOME menu sound this boot"); }
                    os::SleepThread(TimeSpan::FromSeconds(5));
                    continue;
                }
                failures = 0;
                LogLine("audio: the HOME menu streams - recording %s mix (aruid %llu)",
                        who, static_cast<unsigned long long>(pid.value));
                HomeVolumes(pid.value, who);
                g_home_running.store(true, std::memory_order_relaxed);
                u64 bytes = 0;
                u32 peak = 0, windows = 0, loud = 0;
                u64 win_t0 = armTicksToNs(armGetSystemTick());
                while (HomeWanted() && album==AlbumAudioPid()) {
                    if (R_FAILED(eventWait(&ev, 40000000))) { continue; }
                    if (!HomeWanted() || album!=AlbumAudioPid()) break;
                    const bool ok = RecRelease(&srv, HomeRec, [&](const u8 *pcm, size_t n) {
                        const u32 p = Peak(pcm, n);
                        if (p > peak) { peak = p; }
                        if (p != 0) { ++loud; }
                        bytes += n;
                        Push(pcm, n & ~static_cast<size_t>(3));
                    });
                    if (!ok) { if(!album) ++failures; break; }
                    /* the first minute, every 10 s: is there any sound in it - the
                     * one thing this recorder is not yet known to give on every firmware */
                    if (windows < 6 && armTicksToNs(armGetSystemTick()) - win_t0 >= UINT64_C(10000000000)) {
                        ++windows;
                        LogLine("audio: HOME menu recorder (%s), %u0 s in: %llu KB so far, loudest sample %u of 32767, %u buffers with sound%s",
                                who, windows, static_cast<unsigned long long>(bytes >> 10), peak, loud, peak == 0 ? " (silence)" : "");
                        peak = 0;
                        loud = 0;
                        win_t0 = armTicksToNs(armGetSystemTick());
                    }
                }
                g_home_running.store(false, std::memory_order_relaxed);
                RecClose(&srv, &ev);
                LogLine("audio: the HOME menu's recorder closed after %llu KB", static_cast<unsigned long long>(bytes >> 10));
            }
        }

    }

    void WakeGameAudio() { os::SignalEvent(std::addressof(g_game_wake)); }

    void StartAudio() {
        os::InitializeEvent(std::addressof(g_home_wake),false,os::EventClearMode_AutoClear);
        os::InitializeEvent(std::addressof(g_game_wake),false,os::EventClearMode_AutoClear);
        /* v0.7.24 (#95): the sound threads run with the server threads, above
         * the file system's - at the base priority, a game loading assets kept
         * them off core 3 long enough for the final output recorder's four
         * 21 ms buffers to overflow (172-180 KB/s of the 187.5 a second in
         * the first minute on 23.5.0; the viewer ran dry about once a second).
         * Each wakes for one 4 KB copy every 21 ms and blocks otherwise. */
        SFT_ABORT_UNLESS(os::CreateThread(std::addressof(g_audio_thread), AudioThread, nullptr,
                                        g_audio_stack, sizeof(g_audio_stack),
                                        ServerThreadPriority));
        os::SetThreadNamePointer(std::addressof(g_audio_thread), "OmniRec.Audio");
        os::StartThread(std::addressof(g_audio_thread));
        NoteThread(std::addressof(g_audio_thread));
        /* v0.7.17: the final output recorder, for games grc:d has no sound for */
        SFT_ABORT_UNLESS(os::CreateThread(std::addressof(g_rec_thread), RecThread, nullptr,
                                        g_rec_stack, sizeof(g_rec_stack),
                                        ServerThreadPriority));
        os::SetThreadNamePointer(std::addressof(g_rec_thread), "OmniRec.AudRec");
        os::StartThread(std::addressof(g_rec_thread));
        NoteThread(std::addressof(g_rec_thread));
        /* v0.7.22: the HOME menu's recorder, while the HOME menu streams */
        SFT_ABORT_UNLESS(os::CreateThread(std::addressof(g_home_thread), HomeThread, nullptr,
                                        g_home_stack, sizeof(g_home_stack),
                                        ServerThreadPriority));
        os::SetThreadNamePointer(std::addressof(g_home_thread), "OmniRec.AudHome");
        os::StartThread(std::addressof(g_home_thread));
        NoteThread(std::addressof(g_home_thread));
    }

    void AudioAttachRing(u8 *ring) {
        AudioFlush();
        g_audout_ns.store(0);
        g_rec_sound_ns.store(0);
        g_ring.store(ring);
        g_audio_active.store(true);
        os::SignalEvent(std::addressof(g_home_wake));
        WakeGameAudio();
    }

    void AudioDetachRing() {
        g_ring.store(nullptr);
        while (g_ring_users.load() != 0) { os::SleepThread(TimeSpan::FromMilliSeconds(1)); }
        constexpr const char* names[]={"grc","audrec","audout"};
        for(unsigned i=0;i<Sources;++i) {
            const auto &h=health[i];
            if(h.frames) LogLine("audio: input=%s observed_ms=%llu accepted_ms=%llu quiet_runs=%u longest_quiet_ms=%llu sound_resumed=%u audible_switches_to=%u",
                names[i],(unsigned long long)(h.frames/48),(unsigned long long)(h.used/48),
                h.quietRuns,(unsigned long long)(h.longest/48),h.returns,audibleChanges[i]);
        }
        if(probes) LogLine("audio: native_zero_probes=%u audible_fallbacks=%u",probes,switches);
    }

    size_t AudioTake(u8 *dst, size_t max,u64 &endUs) {
        RingLock lock;
        u8 *const ring = g_ring.load();
        if (ring == nullptr) { return 0; }
        const size_t head = g_head.load(std::memory_order_acquire);
        size_t tail = g_tail.load(std::memory_order_relaxed);
        size_t n = head - tail;
        if (n > max) { n = max; }
        n &= ~static_cast<size_t>(3);
        for (size_t i = 0; i < n; ) {
            const size_t at = (tail + i) % RingSize;
            const size_t k = (RingSize - at) < (n - i) ? (RingSize - at) : (n - i);
            std::memcpy(dst + i, ring + at, k);
            i += k;
        }
        endUs=omnirec::audio::pcmEndUs(pcmEnd,head-tail-n);
        g_tail.store(tail + n, std::memory_order_release);
        sft::volume::Apply(dst, n, g_stream_volume.load(std::memory_order_relaxed));   /* PR #121: 100% leaves it untouched */
        return n;
    }

    bool AudioOutWanted() {
        if (!g_audio_active.load(std::memory_order_relaxed) || g_home_running.load(std::memory_order_relaxed)) { return false; }
        const u64 now = armTicksToNs(armGetSystemTick());
        const u64 grc = g_grc_data_ns.load(std::memory_order_relaxed);
        if (omnirec::audio::nativeReady(now,grc)) { return false; }
        const u64 rec = g_rec_sound_ns.load(std::memory_order_relaxed);
        if (omnirec::audio::recent(now,rec,160000000)) { return false; }
        return true;
    }

    void AudioOutBegin(size_t &cursor,u64 &generation,size_t packet_bytes) {
        RingLock lock;
        const u64 now=armTicksToNs(armGetSystemTick());
        const size_t tail=g_tail.load(std::memory_order_relaxed);
        if(!g_last_was_audout || !g_mix_anchor_ns) {
            ++g_mix_generation;g_last_was_audout=true;
            g_mix_anchor_ns=now;g_mix_anchor_pos=tail;
        }
        size_t clock=g_mix_anchor_pos+sft::mix::ClockBytes(now-g_mix_anchor_ns);
        // Reset a long idle epoch instead of queueing its entire silent gap.
        if(clock>tail && clock-tail>=RingSize-4){
            ++g_mix_generation;g_mix_anchor_ns=now;g_mix_anchor_pos=tail;clock=tail;
        }
        cursor=sft::mix::Begin(cursor,generation!=g_mix_generation,clock,packet_bytes);
        generation=g_mix_generation;
    }

    void AudioOutFeed(const u8 *pcm, size_t n, u32 channels,size_t &cursor) {
        if (channels == 2) { MixPush(pcm, n & ~static_cast<size_t>(3),cursor); return; }
        if (channels == 0 || channels > 8) { return; }
        /* Preserve stereo directly; six-channel narration joins the first pair. */
        alignas(8) u8 st[1024];
        const size_t frame = static_cast<size_t>(channels) * 2;
        size_t o = 0;
        for (size_t i = 0; i + frame <= n; i += frame) {
            const u8 *f = pcm + i;
            sft::pcm::StereoFrame(f,channels,st+o);
            o += 4;
            if (o == sizeof(st)) { MixPush(st,o,cursor); o = 0; }
        }
        if (o != 0) { MixPush(st,o,cursor); }
    }

    void AudioFlush() {
        RingLock lock;
        probe={}; pcmEnd=0; probes=switches=0;
        for(unsigned i=0;i<Sources;++i) { health[i]={}; audibleChanges[i]=0; }
        audibleSource=Sources;
        ++g_mix_generation;g_mix_anchor_ns=0;
        g_tail.store(g_head.load(std::memory_order_acquire), std::memory_order_release);
    }

}
