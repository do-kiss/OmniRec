<p align="center"><img src="overlay/icon.jpg" width="88" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Record anywhere on Nintendo Switch, with no fixed time limit.<br>Save directly to your SD card without a PC or capture card.</p>
<p align="center"><b>English</b> · <a href="README.zh-CN.md">简体中文</a> · <a href="https://github.com/do-kiss/OmniRec/releases">Download</a> · <a href="BUILD.md">Build and test</a> · <a href="https://github.com/do-kiss/OmniRec/issues">Report an issue</a></p>

<p align="center"><a href="assets/readme/omnirec-record-save.gif"><img src="assets/readme/omnirec-record-save.gif" width="720" alt="The red circle marks the Capture button. Hold it to record, then hold it again to stop and save."></a></p>

From anywhere on your Switch, **hold Capture for 1.5 seconds** to start the countdown. Hold it again to stop and save. The on-screen timer stays out of your video by default.

## Set up OmniRec and record your first clip

1. Set up [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) and [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay). Check compatibility on the [Releases page](https://github.com/do-kiss/OmniRec/releases), download the matching package and merge its `atmosphere`, `switch` and `config` folders into the root of your SD card.
2. Start the console and open **OmniRec** in Ultrahand. If **Sys-module** is off, select it and press **A**. Press **Y** to toggle auto-start independently. New installations have auto-start enabled.
3. Hold Capture, or select **Record** in OmniRec and **hold A for 0.8 seconds**. By default, the timer appears after a three-second countdown.
4. Hold Capture again, or select **Stop & save** and hold **A**. When **Saved** appears, press **→** on the main screen to see your recordings. Videos are saved in `sdmc:/OmniRec/`.

| Ready · Recording limits and shortcut | Recording · Live FPS and estimated time left |
| :---: | :---: |
| [![Ready · Recording limits and shortcut](assets/readme/ready.jpg)](assets/readme/ready.jpg) | [![Recording · Live FPS and estimated time left](assets/readme/recording.jpg)](assets/readme/recording.jpg) |

While recording, the time next to **Free space** estimates how much longer you can record at the current average bitrate.

### Cancel the countdown

During the countdown, release Capture and **hold it again**. The countdown pauses after 0.5 seconds. Keep holding until you reach the configured hold time to cancel, or release early to resume.

<p align="center"><a href="assets/readme/omnirec-countdown-cancel.gif"><img src="assets/readme/omnirec-countdown-cancel.gif" width="720" alt="Holding the highlighted Capture button again during the countdown brings up the Cancelled message."></a></p>

## Browse and manage recordings

Press **→** on the main screen to open **Recordings** and **←** to return. You can manage earlier recordings while recording a new one. The current session appears after it’s saved.

| Browse recordings by date | Inspect video and audio details |
| :---: | :---: |
| [![Browse recordings by date](assets/readme/recordings.jpg)](assets/readme/recordings.jpg) | [![Inspect video and audio details](assets/readme/video-details.jpg)](assets/readme/video-details.jpg) |

Recordings are grouped by start date. Parts of a split recording stay together even if you rename them in the same folder. Press **A** to check timestamps, file size, resolution, frame count, average FPS, bitrates and audio details. Older recordings may take longer to read. For split recordings, you can also see each filename and its size.

| Input | Action |
| --- | --- |
| **L** | Switch the second line between filename and duration. The default is the filename of the first part |
| **R** | Switch the top right between file size (default) and duration |
| **ZL** | Toggle selection. Hold and move up or down to select or deselect a range |
| **Y** / **B** | Press Y to select all or deselect all. Press B to clear the selection |

**Delete recordings** by holding **ZR** for 0.8 seconds. When the selection reaches the bin, keep holding **ZR** and press **A** to delete permanently. Release **ZR** before confirming to cancel. With nothing selected, this affects only the focused recording. Deleting a split recording removes all its parts.

<details>
<summary>Watch the deletion demo</summary>

<p align="center"><a href="assets/readme/demo.gif"><img src="assets/readme/demo.gif" width="720" alt="OmniRec on Switch, opening Recordings from the main screen and holding ZR to delete a recording"></a></p>

</details>

## Capture button and shortcuts

| Default input | Action |
| --- | --- |
| Tap Capture | Take a system screenshot |
| Double-tap Capture | Save a system replay in supported games |
| Hold Capture for 1.5 seconds | Start recording or stop and save |
| Hold Capture again during the countdown | Cancel recording |

Under **Settings → Shortcut**, select a button combination or move the hold-time slider all the way left to disable the shortcut. When using Capture, you can choose a double tap, a triple tap or no replay action. The tap interval defaults to **180 ms** and ranges from 100 to 400 ms. A longer interval delays single-tap screenshots.

<p align="center"><a href="assets/readme/shortcut.jpg"><img src="assets/readme/shortcut.jpg" width="720" alt="Shortcut settings with a 1.5-second hold and a 180 ms double-tap interval"></a></p>

> **Restore the Capture button before uninstalling.** While the module is running with Capture as its shortcut, OmniRec temporarily disables the system mapping and reads the button directly. If the console reports a mapping change, keep the mapping to continue using OmniRec. Before uninstalling, connect your controllers, switch to a button combination or turn off the module, then check that Capture works normally.

## Choose what appears in your video

Open **Settings → Visibility**. Each switch controls the saved video independently of what you see on screen. For example, when recording a tutorial, you can show viewers the OmniRec menu while keeping the timer to yourself.

| On-screen element | Recorded by default |
| --- | --- |
| Ultrahand and other overlays | Yes, with one shared switch |
| OmniRec menu | Yes |
| Recording badge | No |
| Volume bar, Quick settings and Power menu | Yes, with a separate switch for each |

<p align="center"><a href="assets/readme/visibility.jpg"><img src="assets/readme/visibility.jpg" width="720" alt="Five of the six visibility switches are on"></a></p>

## Visuals & haptics

Open **Settings → Visuals & haptics** to customize on-screen cues, controller rumble and the HOME button light.

<p align="center"><a href="assets/readme/indicators.jpg"><img src="assets/readme/indicators.jpg" width="720" alt="Recording settings with Visuals &amp; haptics selected below Video format"></a></p>

Under **On-screen cues**, set the countdown to 1–5 seconds or turn it off. Place the recording badge at the left, center or right of either the top or bottom edge, or hide it. The countdown and badge have separate transparency controls. If you close the menu during a countdown, it continues on screen.

### Controller feedback

Press **A** on **Controller feedback** to cycle through **Default**, **Custom** and **Off**. The default profile gives a cue each second of the countdown. The HOME light breathes while recording and blinks slowly while paused. You can preview the default effects with **Y** in a scene. Choose **Custom** to edit individual effects. Switching modes keeps your custom settings.

<p align="center"><a href="assets/readme/controller-feedback.jpg"><img src="assets/readme/controller-feedback.jpg" width="720" alt="Six feedback settings with example patterns, including a breathing HOME light while recording"></a></p>

### Try a countdown pattern

1. Enable the countdown, set **Controller feedback** to **Custom** and open **Countdown**. Press **A** on **Trigger mode** to switch between **At start only** and **Every second**.
2. Choose a rumble pattern, a light pattern or both. The example below pairs **Short** rumble at 60% strength with a **Heartbeat** light.
3. Press **Y** anywhere on this page to preview the countdown ring and controller effects together without starting a recording. Press **Y** again to restart the preview.

<p align="center"><a href="assets/readme/countdown-feedback.jpg"><img src="assets/readme/countdown-feedback.jpg" width="720" alt="Countdown set to Every second with Short rumble at 60%, Heartbeat light and Y Preview in the footer"></a></p>

With **Every second**, a three-second countdown gives you a cue at **3, 2 and 1**. **On start** plays separately when OmniRec receives the first video frame.

## Picture, sound and filenames

<p align="center"><a href="assets/readme/video.jpg"><img src="assets/readme/video.jpg" width="720" alt="High quality with 1080p and 60 FPS limits and audio enabled"></a></p>

- **Video** uses hardware H.264 encoding with three quality levels. Choose a resolution limit of 720p or 1080p and a frame rate limit of 30 or 60 FPS. Actual output depends on the source and available resources.
- **Audio and format** — Choose MKV (default) or MP4, with optional lossless 48 kHz, 16-bit stereo PCM audio. OmniRec writes the duration and a keyframe index when it saves an MKV so players can show progress and seek through the video.

<p align="center"><a href="assets/readme/naming.jpg"><img src="assets/readme/naming.jpg" width="720" alt="Filename preview, time options, naming formats and prefix switch"></a></p>

- **Filenames** can use the start time, end time, duration or both timestamps. Preview the Standard, Compact and Full formats and toggle the OmniRec prefix. A typical filename is `OmniRec-Start-20261227-012752.mkv`.
- **Automatic splitting** keeps a session together across files. When you switch to HOME, OmniRec waits for a keyframe and continues in the same file if the encoding parameters match. A change in parameters or a file reaching about 3 GiB can start another part. Only split recordings get part numbers.

## Files and troubleshooting

| SD card path | Contents |
| --- | --- |
| `/OmniRec/` | MKV or MP4 recordings |
| `/config/OmniRec/config.ini` | Recording, shortcut, visual, controller feedback, naming and list preferences |
| `/config/OmniRec/lang/` | 14 languages, selected according to Ultrahand’s language |
| `/config/OmniRec/log/` | Optional logs named by the local start time of each module session |

<details>
<summary><b>The module cannot start, or free memory does not recover immediately</b></summary>

OmniRec and Switch Frame Tap use the same capture service. Run only one at a time and disable auto-start for the other.

The header shows free system memory. When you turn the module off, a game or system process may still have an open connection. The core continues forwarding requests until those connections close. Save your progress and close the game to release its connections.

</details>

<details>
<summary><b>My MP4 recording plays without sound</b></summary>

Some players don’t support PCM audio in MP4 files. Try a player that supports PCM in MP4, or choose MKV for future recordings.

</details>

<details>
<summary><b>Collect logs and report a problem</b></summary>

Logging is off by default. Enable **Settings → Debug → Log** and reproduce the issue. When [filing a report](https://github.com/do-kiss/OmniRec/issues), include your firmware, Atmosphère, Ultrahand and OmniRec versions, recording settings and steps to reproduce the problem. Remove personal information before sharing logs.

</details>

## Credits

**dokiss / 忘忧** · [GNU GPL v2](LICENSE) · [Build and test](BUILD.md)

The capture core and memory helper are adapted from Tomas Uribe’s [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap). The overlay uses [libultrahand](https://github.com/ppkantorski/libultrahand) and adapts module controls and memory reporting from [ovl-sysmodules](https://github.com/ppkantorski/ovl-sysmodules). See [NOTICE](NOTICE) for additional credits and licensing details.
