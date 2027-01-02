<p align="center"><img src="overlay/icon.jpg" width="88" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Record anywhere on Nintendo Switch, with no fixed time limit.<br>Save directly to your SD card without a PC or capture card.</p>
<p align="center"><b>English</b> · <a href="README.zh-CN.md">简体中文</a> · <a href="https://github.com/do-kiss/OmniRec/releases">Download</a> · <a href="BUILD.md">Build and test</a> · <a href="https://github.com/do-kiss/OmniRec/issues">Report an issue</a></p>

<p align="center"><a href="assets/readme/omnirec-record-save.gif"><img src="assets/readme/omnirec-record-save.gif" width="720" alt="The red circle marks the Capture button. Hold it to record, then hold it again to stop and save."></a></p>

**Hold Capture for 1.5 seconds** to start recording anywhere on your Switch. **Double-tap** to pause or resume. Hold Capture again to stop and save. The recording badge stays out of your video by default.

## Set up OmniRec and record your first clip

1. Set up [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) and [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay). Download the matching package from [Releases](https://github.com/do-kiss/OmniRec/releases) and merge its `atmosphere`, `switch` and `config` folders into the root of your SD card.
2. Start the console and open **OmniRec** in Ultrahand. If **Sys-module** is off, select it and press **A**. Press **Y** on the same row to toggle auto-start. New installations have auto-start enabled.
3. Select **Record** and **hold A for 0.8 seconds**. Recording starts after a three-second countdown by default. On the main screen, **hold X for 0.5 seconds** to pause or resume.
4. Select **Stop & save** and hold **A**. Once saved, press **X** to see the last recording’s details or **→** to browse all recordings in `sdmc:/OmniRec/`.

<table>
  <tr><th width="50%">Main screen</th><th width="50%">Stop timer</th></tr>
  <tr>
    <td><a href="assets/readme/ready.jpg"><img src="assets/readme/ready.jpg" alt="Ready to record with the Capture shortcut and stop timer off"></a></td>
    <td><a href="assets/readme/stop-timer.jpg"><img src="assets/readme/stop-timer.jpg" alt="Five-minute timer with five presets and three custom slots"></a></td>
  </tr>
</table>

### Stop automatically

Before recording, open **Stop timer**. Press **X** to cycle through five presets and three custom slots, or tap a duration. Use **← / →** to choose hours, minutes or seconds and **↑ / ↓** to adjust the value. Custom slots remember your edits.

Press **A** to apply a duration from **1 second to 4 hours**, or **Y** to turn the timer off. The timer counts only the time you record and pauses when you pause recording.

While recording, **Stops in** shows how long until OmniRec stops and saves. The time beside **Free space** estimates how much more video fits on the SD card at the current average bitrate.

### Cancel the countdown

Release Capture and **hold it again** during the countdown. After 0.5 seconds the countdown pauses. Keep holding until you reach the configured hold time to cancel, or release early to resume.

<p align="center"><a href="assets/readme/omnirec-countdown-cancel.gif"><img src="assets/readme/omnirec-countdown-cancel.gif" width="720" alt="Holding the highlighted Capture button again during the countdown brings up the Cancelled message."></a></p>

## Capture button and shortcuts

| Default input | Action |
| --- | --- |
| Tap Capture | Take a system screenshot |
| Double-tap Capture | Pause or resume recording |
| Triple-tap Capture | Save a system replay in supported games |
| Hold Capture for 1.5 seconds | Start recording or stop and save |
| Hold Capture again during the countdown | Cancel recording |

Open **Settings → Shortcuts** to configure **Start / Stop**, **Pause / Resume** and **Save replay** independently.

<table>
  <tr><th width="50%">Button assignments</th><th width="50%">Start / Stop</th></tr>
  <tr>
    <td><a href="assets/readme/shortcut.jpg"><img src="assets/readme/shortcut.jpg" alt="Three Capture shortcuts with a 180 ms tap interval"></a></td>
    <td><a href="assets/readme/shortcut-trigger.jpg"><img src="assets/readme/shortcut-trigger.jpg" alt="Hold Capture for 1.5 seconds or choose a button combination"></a></td>
  </tr>
</table>

- **Trigger mode** cycles through **Off**, **Press** and **Hold**. With **Press**, choose a button combination, double-tap Capture or triple-tap Capture. With **Hold**, choose Capture or a combination and set the hold time from 0.5 to 3 seconds.
- **Tap interval** defaults to **180 ms** and ranges from 100 to 400 ms. A longer interval gives you more time between taps but delays single-tap screenshots.

> **Restore Capture before uninstalling.** OmniRec temporarily disables the system mapping when a shortcut uses Capture. If the console reports a mapping change, keep the mapping to continue using OmniRec. Before uninstalling, connect your controllers, turn off **Sys-module** and check that Capture works normally.

## Browse and manage recordings

Press **→** on the main screen to open **Recordings** and **←** to return. You can manage earlier recordings while recording a new one. The current session appears after it’s saved.

<table>
  <tr><th width="50%">Browse recordings by date</th><th width="50%">Inspect video and audio details</th></tr>
  <tr>
    <td><a href="assets/readme/recordings.jpg"><img src="assets/readme/recordings.jpg" alt="Browse recordings by date"></a></td>
    <td><a href="assets/readme/video-details.jpg"><img src="assets/readme/video-details.jpg" alt="Inspect video and audio details"></a></td>
  </tr>
</table>

Recordings are grouped by start date. Parts of a split recording stay together even if you rename them in the same folder. Press **A** to check timestamps, file size, resolution, frame count, average FPS, bitrates and audio details. Older recordings may take longer to read. For split recordings, you can also see each filename and its size.

For an **Interrupted** recording, wait until recording and saving have finished. Open its details and choose **Recover a copy**. OmniRec tries to save the readable footage in a new file and keeps the original.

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

## Picture, sound and visibility

Open **Settings** to choose how OmniRec records video and audio. You can browse settings during a recording. Stop recording before changing them.

<table>
  <tr><th width="50%">Video and audio</th><th width="50%">Visibility</th></tr>
  <tr>
    <td><a href="assets/readme/video.jpg"><img src="assets/readme/video.jpg" alt="High quality, 1080p and 60 FPS limits, and audio enabled"></a></td>
    <td><a href="assets/readme/visibility-en.jpg"><img src="assets/readme/visibility-en.jpg" alt="Visibility settings with only the recording badge excluded from the video"></a></td>
  </tr>
</table>

- **Video** uses hardware H.264 encoding with three quality levels. Choose a maximum resolution of 720p or 1080p and a frame rate limit of 30 or 60 FPS. Actual output depends on the source and available resources.
- **Record audio** adds lossless 48 kHz, 16-bit stereo PCM audio.
- **Visibility** controls what appears in the saved video. You can show the OmniRec menu in a tutorial while keeping the timer visible only on your screen.

| On-screen element | Recorded by default |
| --- | --- |
| Ultrahand and other overlays | Yes, with one shared switch |
| OmniRec menu | Yes |
| Recording badge | No |
| Volume bar, Quick settings and Power menu | Yes, with a separate switch for each |

## File format and naming

<table>
  <tr><th width="50%">Recording and saving</th><th width="50%">Filename preview</th></tr>
  <tr>
    <td><a href="assets/readme/saving.jpg"><img src="assets/readme/saving.jpg" alt="Recording settings with MKV selected and logging off"></a></td>
    <td><a href="assets/readme/naming.jpg"><img src="assets/readme/naming.jpg" alt="Start time, Standard format and the OmniRec prefix selected"></a></td>
  </tr>
</table>

- **Video format** lets you choose MKV (default) or MP4. When saving an MKV, OmniRec writes the duration and a keyframe index so players can show progress and seek through the video.
- **Naming** lets you use the start time, end time, duration or both timestamps. Preview the Standard, Compact and Full formats and toggle the OmniRec prefix. A typical filename is `OmniRec-Start-20261227-012752.mkv`.
- **Automatic splitting** keeps a session together across files. When you switch to HOME, OmniRec waits for a keyframe and continues in the same file if the encoding parameters match. A change in parameters or a file reaching about 3 GiB can start another part. Only split recordings get part numbers.

## Visuals & haptics

Open **Settings → Visuals & haptics** to adjust the countdown, recording badge, controller rumble and HOME button light.

<table>
  <tr><th width="50%">On-screen cues</th><th width="50%">Controller feedback</th></tr>
  <tr>
    <td><a href="assets/readme/indicators.jpg"><img src="assets/readme/indicators.jpg" alt="Three-second countdown with 20% transparency and a top-right badge with 35% transparency"></a></td>
    <td><a href="assets/readme/controller-feedback.jpg"><img src="assets/readme/controller-feedback.jpg" alt="Custom rumble and HOME light settings for nine scenes, including pause and resume"></a></td>
  </tr>
</table>

**On-screen cues** let you set a countdown of 1–5 seconds or turn it off. Place the badge at the left, center or right of either the top or bottom edge, or hide it. The countdown and badge have separate transparency controls. If you close the menu during a countdown, it continues on screen.

### Controller feedback

Press **A** on **Controller feedback** to cycle through three modes.

| Mode | Behavior |
| --- | --- |
| **Default** | Get a cue each second of the countdown. The HOME light breathes while recording and blinks slowly while paused. |
| **Custom** | Set rumble and light effects for each of the nine scenes. Your settings are kept when you switch modes. |
| **Off** | Turn off controller rumble and HOME light effects. On-screen cues stay as configured. |

<details>
<summary><b>Try a countdown pattern</b></summary>

1. Enable the countdown, set **Controller feedback** to **Custom** and open **Countdown**.
2. Under **Trigger mode**, choose **At start only** or **Every second**. The example below uses **At start only**, a **Short** rumble at **50%** strength and **1 flash** of the HOME light.
3. Press **Y** to preview the countdown ring and controller effects together. Press **Y** again to restart the preview. You can also preview scenes in **Default** mode.

<p align="center"><a href="assets/readme/countdown-feedback.jpg"><img src="assets/readme/countdown-feedback.jpg" width="720" alt="Countdown feedback set to At start only, with a short rumble at 50% strength and one HOME light flash"></a></p>

With **Every second**, a three-second countdown gives you a cue at **3, 2 and 1**. **On start** plays separately when OmniRec receives the first video frame.

</details>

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
