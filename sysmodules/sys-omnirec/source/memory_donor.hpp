// B lends temporary Applet-pool transfer memory without surrendering its session PID.
#pragma once
#include <stratosphere.hpp>

namespace ams::mitm::applet {

    /* Requests a loan from B and maps its memory; true with the region on success.
     * Blocks up to a few seconds. Not for IPC handler threads. */
    bool DonorObtain(uintptr_t *out_addr, size_t *out_size);
    /* Unmaps the region and returns the loan. */
    void DonorRelease();
    bool DonorIdle();
    bool DonorActive();
    /* An applet that needs the pool is open (the browser: manuals, news,
     * eShop) - the donor must not take its memory now. out_mb: Applet group
     * memory in use. */
    bool AppletBusy(u64 *out_mb = nullptr);
    /* Album title 010000000000100D is up - stock photoViewer, hbmenu, or SwitchU. */
    bool SwitchUOpen();   /* PR #56: SwitchU installed and running in the Album's place */
    bool SwitchUMenuClosed();   /* SwitchU installed and nothing in the Album's place: a game is in front */
    /* v0.7.15: what the viewer is told while AppletBusy holds the stream:
     * the keyboard has its own message (beside System Settings it always
     * pauses the stream) */
    bool KeyboardHoldsStream();
    /* v0.7.18: the donor was taken smaller (beside the Album or System
     * Settings) and the Applet pool has room for the full one again - true at
     * most once a minute, logged; the stream then sets up again on it */
    bool DonorCanGrow();

    /* Set when an applet starts while the donor's memory is in use: the
     * stream stops and the memory goes back at once (the browser's big
     * allocation follows its start by ~0.5-3 s). Cleared by the next setup. */
    extern std::atomic<bool> g_applet_needs_memory;
    void StartAppletWatch();
    /* v0.7.10: am is about to start a browser applet (applet_manager.cpp):
     * stop the stream and give the memory back first; no donor for a few
     * seconds after, so the applet gets its share. Blocks up to ~1.5 s. */
    void PrepareForApplet(u32 applet_id);
    /* exp/detach-on-home: game stopped presenting (HOME / SwitchU). Force the
     * stream to give the donor's memory back immediately and hold engine
     * re-setup for a few seconds so Album is not racing a 42 MB remount. */
    void PrepareForHomeMenu(bool albumExit=false);
    /* v0.7.16: a web applet (browser, eShop, manuals, OfflineWeb) is running */
    bool WebAppletOpen();
    bool AppletHoldActive();
    bool AlbumHoldPending();
    /* Present stall alone is not HOME (loads pause queueBuffer too). Detach when
     * HOME was pressed (stall >= 50 ms), or stall >= probe_ms with Album /
     * applet confirm, or stall >= fallback_ms. out_reason may be null. */
    bool HomeDetachShouldFire(u64 stall_age_ms, u32 probe_ms, u32 fallback_ms, const char **out_reason);

    u32 DonorRequest();
    bool DonorAccept(u32 request,u64 size,os::NativeHandle tmem,u64 nvSize,os::NativeHandle nv);
    void DonorAcceptNv(u64 size, os::NativeHandle tmem);
    bool DonorTakeNvTmem(os::NativeHandle *out, u64 *out_size);
    void DonorFailed(u32 request,u32 rc);


    /* v0.7.14: the donor asks this before it takes its heap (omrec 13) */
    u32 DonorCapMb();

}
