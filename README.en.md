<p align="center"><img src="overlay/icon.jpg" width="96" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Record Nintendo Switch gameplay and the HOME menu directly to your SD card.</p>
<p align="center"><a href="README.md">简体中文</a> · <b>English</b> · <a href="BUILD.md">Build and test</a> · <a href="LICENSE">GPLv2</a></p>

OmniRec is a local screen recorder for Atmosphère and Ultrahand. Hold a shortcut to start recording, close the menu and follow the timer at the edge of the screen. Hold the shortcut again to save. No PC or capture card is needed during recording.

**Development version 0.9.29** targets Switch firmware 23.6.0 and Atmosphère 1.12.3. Capture availability depends on the game and system surface. Make a short test recording and check playback with sound before a long session.

## What gets saved

- Hardware-encoded H.264 with selectable 720p or 1080p and 30 or 60 FPS limits, three quality levels and optional 48 kHz stereo PCM audio.
- MKV by default. For fragmented MP4, go to **Recording settings → Recording and saving → Video format**. Some players cannot decode PCM audio in MP4. Use MKV if you encounter silent playback.
- When moving between games and HOME, the recorder waits for a keyframe and keeps writing to the same file when the encoder settings are compatible. Changes in stream parameters or reaching about 3 GiB can start another part. History groups parts by an embedded recording ID, even after a rename.
- Configurable filename patterns, a countdown of up to five seconds and six positions for the optional timer. Adjust countdown and timer opacity separately.

## Install

1. Set up [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) and [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay). OmniRec includes its own capture core. Disable Switch Frame Tap and its auto-start before rebooting if it owns the capture service.
2. [Build the SD card folder](BUILD.md). The GitHub source archive is not an installable package.
3. Finish saving any recordings, back up your settings and power off. Merge the generated `atmosphere`, `config` and `switch` directories into the SD card root, including the hidden `switch/.overlays/` directory.
4. Boot to HOME, open OmniRec in Ultrahand and check the overlay and module versions. Select **sys-module** and press **A** if the service is off.

Update all three modules, the overlay and the languages together. Only the launcher ships with a `boot2.flag`. Check auto-start after updating if you previously disabled it.

## Controls

| Where | Input | Action |
| --- | --- | --- |
| Home page | Hold A for 0.8 s | Start or stop and save |
| Outside the menu | Hold ZL + ZR + ↓ for 1.5 s by default | Toggle recording. Both shortcut and hold time can be changed |
| Countdown | Release and hold again | Pause after 0.5 s. Hold to the trigger threshold to cancel, or release early to resume |
| Module row | A / Y | Toggle the service / toggle auto-start |
| Home / Recordings | → / ← | Open recordings / go back |
| Recordings | ZL / A | Toggle duration and filename / show details |
| Selected recording | Hold ZR for 0.8 s, keep holding and press A | Permanently delete all parts. Release ZR before confirming to cancel |

The countdown continues when you close the overlay. You can manage older videos while recording. The current session stays hidden until saving finishes.

## Files and support

Recordings live in `sdmc:/OmniRec/`. Settings, 14 language packs and logs are in `sdmc:/config/OmniRec/`. The overlay follows Ultrahand’s language. The header shows free system memory. After disabling the service, existing sessions can delay memory recovery. Save and close the game to release its connections. Persistent system sessions may require a reboot.

When [reporting a problem](https://github.com/do-kiss/OmniRec/issues), include the firmware, Atmosphère, Ultrahand and OmniRec versions, recording settings and reproduction steps. Remove private information from log excerpts.

## Credits

**dokiss / 忘忧** · [GNU GPL v2](LICENSE)

Capture and memory management derive from Tomas Uribe’s [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap). The overlay uses [libultrahand](https://github.com/ppkantorski/libultrahand) and adapts controls and the memory widget from [ovl-sysmodules](https://github.com/ppkantorski/ovl-sysmodules). See [NOTICE](NOTICE) for provenance and attribution.
