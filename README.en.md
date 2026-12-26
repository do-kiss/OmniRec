<p align="center"><img src="overlay/icon.jpg" width="96" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Record Nintendo Switch gameplay and the HOME menu directly to your SD card.</p>
<p align="center"><a href="README.md">简体中文</a> · <b>English</b> · <a href="BUILD.md">Build and test</a> · <a href="LICENSE">GPLv2</a></p>

OmniRec is a local screen recorder for Atmosphère and Ultrahand. Hold a shortcut to start recording, close the menu and follow the timer at the edge of the screen. Hold the shortcut again to save. No PC or capture card is needed during recording.

**Development version 0.9.44** targets Switch firmware 23.6.0 and Atmosphère 1.12.3. Capture availability depends on the game and system surface. Make a short test recording and check playback with sound before a long session.

## What gets saved

- Hardware-encoded H.264 with selectable 720p or 1080p and 30 or 60 FPS limits, three quality levels and optional 48 kHz stereo PCM audio.
- MKV by default. For fragmented MP4, go to **Recording settings → Recording and saving → Video format**. Some players cannot decode PCM audio in MP4. Use MKV if you encounter silent playback.
- When moving between games and HOME, the recorder waits for a keyframe and keeps writing to the same file when the encoder settings are compatible. Changes in stream parameters or reaching about 3 GiB can start another part. History groups parts by an embedded recording ID, even after a rename.
- Configurable filename patterns, a countdown of up to five seconds and six positions for the optional timer. Adjust countdown and timer opacity separately.

## Quick start

[Download OmniRec-0.9.44.zip](https://github.com/do-kiss/OmniRec/releases/download/v0.9.44/OmniRec-0.9.44.zip) · [Release notes](https://github.com/do-kiss/OmniRec/releases/tag/v0.9.44)

OmniRec runs on [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) with [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay). Open OmniRec in Ultrahand. If **sys-module** is off, select it and press **A** to start it immediately. Auto-start is enabled by default. Press **Y** to toggle it independently.

On the home page, hold **A** for 0.8 seconds to start recording. Hold it again to stop and save.

## Controls

| Where | Input | Action |
| --- | --- | --- |
| Home page | Hold A for 0.8 s | Start or stop and save |
| Recording shortcut | Hold Capture for 1.5 s by default | Start or stop recording. The save animation appears inside OmniRec while it is open |
| Capture selected | Single / double press | Take a screenshot / save a system replay in supported games |
| Countdown | Release and hold again | Pause after 0.5 s. Hold to the trigger threshold to cancel, or release early to resume |
| Module row | A / Y | Toggle the service / toggle auto-start |
| Home / Recordings | → / ← | Open recordings / go back |
| Recordings | ZL / A | Toggle duration and filename / show details |
| Selected recording | Hold ZR for 0.8 s, keep holding and press A | Permanently delete all parts. Release ZR before confirming to cancel |

Under Recording settings → Record shortcut, choose double press (default), triple press or disabled for replays. The tap interval defaults to 180 ms and ranges from 100 to 400 ms in 10 ms steps. Longer intervals delay screenshots. Updates preserve existing shortcuts.

**Capture button mapping**　While the module is active and Capture is your shortcut, OmniRec temporarily maps Capture to Disabled and reads raw input. The console may show a button mapping reminder on wake. Keep the current mapping to continue. To restore it, switch to a button combination or turn off the module with the controller connected before uninstalling or removing the SD card.

The countdown continues when you close the overlay. You can manage older videos while recording. The current session stays hidden until saving finishes.

## Files and support

Recordings live in `sdmc:/OmniRec/`. Settings, 14 language packs and logs are in `sdmc:/config/OmniRec/`. The overlay follows Ultrahand’s language. The header shows free system memory. After disabling the service, existing sessions can delay memory recovery. Save and close the game to release its connections.

OmniRec includes its own capture core. It uses the same capture service as Switch Frame Tap. Enable only one at a time and disable auto-start for the other.

When [reporting a problem](https://github.com/do-kiss/OmniRec/issues), include the firmware, Atmosphère, Ultrahand and OmniRec versions, recording settings and reproduction steps. Remove private information from log excerpts.

## Credits

**dokiss / 忘忧** · [GNU GPL v2](LICENSE)

Capture and memory management derive from Tomas Uribe’s [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap). The overlay uses [libultrahand](https://github.com/ppkantorski/libultrahand) and adapts controls and the memory widget from [ovl-sysmodules](https://github.com/ppkantorski/ovl-sysmodules). See [NOTICE](NOTICE) for provenance and attribution.
