#include "hooks.hpp"
#include "recording_input.hpp"
#include "service_manager.hpp"
#include "logger.hpp"
#include "feedback_events.hpp"
#include "feedback_hid.hpp"
#include <cstdio>

namespace ams::mitm::applet {

    namespace {
        /* arm tick of the last HOME-button rising edge (0 = none this boot) */
        constinit std::atomic<u64> g_home_button_tick{0};

        /* v0.7.11: the Capture button is not an Npad button; hid keeps its own
         * state in the same shared memory (read only - no hid:sys call: M99b's
         * EnableAppletToGetInput crashed the HOME menu's controller settings) */
        struct CaptureReader {
            u64 last_sampling = 0;
            bool said_live = false, said_dead = false;
            u64 t0 = 0;
            bool Held() {
                const auto *shm = static_cast<const HidSharedMemory *>(hidGetSharedmemAddr());
                if (shm == nullptr) { return false; }
                const HidCaptureButtonLifo &lifo = shm->capture_button.lifo;
                const u64 tail = lifo.header.tail;
                if (tail >= 17) { return false; }
                const HidCaptureButtonState st = lifo.storage[tail].state;
                if (t0 == 0) { t0 = armTicksToNs(armGetSystemTick()); last_sampling = st.sampling_number; }
                if (st.sampling_number != last_sampling && !said_live) {
                    said_live = true;
                }
                if (!said_live && !said_dead && armTicksToNs(armGetSystemTick()) - t0 > UINT64_C(60000000000)) {
                    said_dead = true;
                    LogLine("shot: the Capture button's state never changed in 60 s - a combo with Capture may not work on this console");
                }
                last_sampling = st.sampling_number;
                return st.buttons != 0;
            }
        };

        /* HOME is also not an Npad bit - same shm layout as Capture.
         * Read-only: no hid:sys (ActivateHomeButton / EnableAppletToGetInput).
         * Only Capture uses the mapping service, never HOME. */
        struct HomeButtonReader {
            u64 last_buttons = 0;
            bool said_live = false, said_dead = false;
            u64 t0 = 0;

            bool PressedEdge() {
                const auto *shm = static_cast<const HidSharedMemory *>(hidGetSharedmemAddr());
                if (shm == nullptr) { return false; }
                const HidHomeButtonLifo &lifo = shm->home_button.lifo;
                const u64 tail = lifo.header.tail;
                if (tail >= 17) { return false; }
                const HidHomeButtonState st = lifo.storage[tail].state;
                if (t0 == 0) { t0 = armTicksToNs(armGetSystemTick()); }
                if (st.sampling_number != 0 && st.buttons != last_buttons && !said_live) {
                    said_live = true;
                    LogLine("homebtn: HOME button shm is live");
                }
                if (!said_live && !said_dead && armTicksToNs(armGetSystemTick()) - t0 > UINT64_C(60000000000)) {
                    said_dead = true;
                    LogLine("homebtn: HOME shm never changed in 60 s - detach will use Album/fallback only");
                }
                const bool held = st.buttons != 0;
                const bool edge = held && last_buttons == 0;
                last_buttons = st.buttons;
                return edge;
            }
        };

        alignas(os::ThreadStackAlignment) constinit u8 g_input_stack[8_KB];   /* v0.7.13: 16, 3 used */
        constinit os::ThreadType g_input_thread;

        constinit os::EventType feedbackWake;
        // Return an absolute wake time so input polling and HID calls do not
        // add their own latency to the next digit or vibration edge.
        u64 StepFeedback() {
            using namespace ::omnirec::feedback;
            static constinit Timeline<Controller> player{};
            static bool ledService=false;
            static constinit Effect running{};
            static u64 devices=0,nextCheck=0,settle=0;
            u64 command=0;
            if(event.load(std::memory_order_relaxed)) {
                lightBusy.store(true);
                command=event.exchange(0);
            }
            if(!command && !player.pending() && !running.light) return 0;
            const auto now=armTicksToNs(armGetSystemTick())/1000000;
            auto ensureLight=[] {
                if(!ledService) ledService=::omnirec::retainLightService();
                return ledService;
            };
            if(command) {
                auto effect=Effect::unpack(uint32_t(command));
                running=Effect::unpack(command>>32);
                auto loop=running;
                player.device.preview=(command&(1ull<<28))!=0;
                player.device.preferred=command>>60;
                player.device.loopPreferred=player.device.preview?owner.load():player.device.preferred;
                player.device.resetResult();
                if(!player.device.loopPreferred) running=loop={};
                devices=player.device.preferred && (effect.enabled() || loop.light)?
                    Controller::topology(player.device.preferred):0;
                nextCheck=now+350;
                settle=0;
                if(!devices) {
                    player.device.failed=(effect.motor?1u:0u)|(effect.light?2u:0u);
                    effect={};
                    loop={};
                } else if((effect.light || loop.light) && !ensureLight()) {
                    if(effect.light) player.device.failed|=Controller::LightAvailable;
                    effect.light=loop.light=0;
                }
                const unsigned seconds=(command>>29)&7;
                const auto end=seconds?previewDeadline(): ::omnirec::feedbackDeadline(now);
                player.begin(effect,loop,now,end,seconds!=0);
                if(player.device.preview) previewResult.store(player.device.result());
            } else if(now>=nextCheck) {
                // Piggyback on input polls. A missing LED does not schedule
                // timer wakes or IPC renewals while waiting for a reconnect.
                nextCheck=now+350;
                const auto live=Controller::topology(player.device.preferred);
                const bool changed=live!=devices;
                if(changed) {
                    devices=live;
                    settle=live && running.light?now+700:0;
                    if(player.digit && !player.previewEnd) {
                        // Retain the real countdown clock, never replay a digit.
                        player.stop(now);
                        player.restUntil=0;
                    } else player.reset(now);
                }
                if(changed || (settle && now>=settle)) {
                    if(!changed) settle=0;
                    if(live && running.light && !player.pending() && ensureLight())
                        player.begin({},running,now);
                }
            }
            const auto wait=player.advance(now,player.digit? ::omnirec::feedbackDeadline(now):0);
            if(ledService && !player.lightDue && !player.loop.light &&
               !(player.digit && (player.cue.light || player.resume.light))) {
                hidsysExit();
                ledService=false;
                lightBusy.store(false);
            } else if(command && !ledService) lightBusy.store(false);
            return player.pending()?now+wait:0;
        }

        void InputThread(void *) {
            bool ready = false;
            bool hid_failed = false;
            PadState pad;
            CaptureReader capture;
            HomeButtonReader home;
            ::omnirec::ShortcutInput input;
            for (;;) {
                if (!ready && !hid_failed) {
                    SmUse sm_hid;
                    const ::Result rh = hidInitialize();
                    LogLine("input: hid up rc=0x%x - HOME watch active", rh);
                    if (R_FAILED(rh)) {
                        hid_failed = true;
                        LogLine("input: no hid - HOME-button detach confirm unavailable this boot");
                    } else {
                        padInitializeAny(&pad);
                        ready = true;
                    }
                }
                const auto feedbackDue=ready?StepFeedback():0;
                bool fastCapture=false;
                if (ready) {
                    using namespace ::omnirec;
                    const auto set=shortcutConfig();
                    padUpdate(&pad);
                    const auto buttons=padGetButtons(&pad);
                    const bool menu=menuKeys(buttons);
                    const bool wasDown=input.holds[shortcut::Record].down;
                    unsigned hint=0,taps=0;
                    const bool physical=captureHeld(capture.Held(),!menu && set.usesCapture(),fastCapture,hint,taps,set);
                    const auto now=armTicksToNs(armGetSystemTick())/1000000;
                    const unsigned fired=input.sample(set,buttons,physical,taps,menu,now);
                    const bool down=input.holds[shortcut::Record].down;
                    const bool record=fired&(1u<<shortcut::Record);
                    // Resolve only completed gestures, including a delayed Capture tap.
                    auto source=[&](shortcut::Action action) {
                        if(!feedback::needsSource.load(std::memory_order_relaxed)) return 0u;
                        const auto key=set.action[action].key;
                        return key==Capture?feedback::Controller::captureSource(hint):
                                            feedback::Controller::buttonsSource(masks[key]);
                    };
                    // Instant gestures must also register intent before completion,
                    // including when a second press cancels a countdown.
                    if((down || record) && !wasDown) shortcutInput(true,false);
                    if(record) shortcutInput(true,true,source(shortcut::Record));
                    if(!down && (wasDown || record)) shortcutInput(false,false);
                    if(!record && !down && (fired&(1u<<shortcut::Pause)))
                        pauseShortcutInput(source(shortcut::Pause));
                    if(fired&(1u<<shortcut::Replay)) replayShortcutInput();
                    if (home.PressedEdge()) {
                        g_home_button_tick.store(armGetSystemTick(), std::memory_order_relaxed);
                        LogLine("homebtn: HOME pressed");
                    }
                }
                const unsigned inputWait=fastCapture?10:(input.fast || ::omnirec::indicatorRunning())?16:100;
                unsigned wait=inputWait;
                if(feedbackDue) {
                    const auto now=armTicksToNs(armGetSystemTick())/1000000;
                    if(feedbackDue<=now) continue;
                    if(feedbackDue-now<wait) wait=unsigned(feedbackDue-now);
                }
                os::TimedWaitEvent(&feedbackWake,TimeSpan::FromMilliSeconds(wait));
            }
        }

        /* M99c: a toast in the top-left corner through Ultrahand, the overlay
         * menu: it shows every "<APP>-*.notify" JSON file in its notifications
         * folder (libultrahand tesla.hpp: "text" required; "title",
         * "duration" in ms, "font_size", "priority" optional) and deletes it
         * when the toast ends. Only if that folder exists - nothing is created
         * for users of another overlay menu. Written under a temporary name
         * and renamed, so it is never read half-written. */
        void Notify(const char *text) {
            constexpr const char Dir[] = "sdmc:/config/ultrahand/notifications";
            fs::DirectoryEntryType t;
            if (R_FAILED(fs::GetEntryType(std::addressof(t), Dir)) || t != fs::DirectoryEntryType_Directory) { return; }
            const unsigned long long ms = armTicksToNs(armGetSystemTick()) / 1000000;
            char tmp[128], dst[128], json[256];
            std::snprintf(tmp, sizeof(tmp), "%s/OmniRec-%llu.tmp", Dir, ms);
            std::snprintf(dst, sizeof(dst), "%s/OmniRec-%llu.notify", Dir, ms);
            const int n = std::snprintf(json, sizeof(json), "{\"title\":\"OmniRec\",\"text\":\"%s\",\"duration\":3000}", text);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(json)) { return; }
            if (R_FAILED(fs::CreateFile(tmp, n))) { return; }
            fs::FileHandle f;
            if (R_FAILED(fs::OpenFile(std::addressof(f), tmp, fs::OpenMode_Write))) { static_cast<void>(fs::DeleteFile(tmp)); return; }
            const bool ok = R_SUCCEEDED(fs::WriteFile(f, 0, json, n, fs::WriteOption::Flush));
            fs::CloseFile(f);
            if (!ok || R_FAILED(fs::RenameFile(tmp, dst))) { static_cast<void>(fs::DeleteFile(tmp)); }
        }


    }

    void NotifyCaptureIssue(const char *text) { Notify(text); }

    void StartRecordingInput() {
        os::InitializeEvent(&feedbackWake,false,os::EventClearMode_AutoClear);
        ::omnirec::feedback::wake.store(+[]{ os::SignalEvent(&feedbackWake); });
        SFT_ABORT_UNLESS(os::CreateThread(std::addressof(g_input_thread), InputThread, nullptr,
                                        g_input_stack, sizeof(g_input_stack),
                                        ThreadBasePriority()));
        os::SetThreadNamePointer(std::addressof(g_input_thread), "OmniRec.Input");
        os::StartThread(std::addressof(g_input_thread));
        NoteThread(std::addressof(g_input_thread));
    }

    u64 HomeButtonTick() { return g_home_button_tick.load(std::memory_order_relaxed); }
    void ConsumeHomeButton() { g_home_button_tick.exchange(0,std::memory_order_relaxed); }

    bool HomeButtonRecent(u32 within_ms) {
        const u64 t = g_home_button_tick.load(std::memory_order_relaxed);
        if (t == 0 || within_ms == 0) { return false; }
        const u64 age_ms = armTicksToNs(armGetSystemTick() - t) / UINT64_C(1000000);
        return age_ms <= within_ms;
    }
}
