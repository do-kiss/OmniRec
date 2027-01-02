<p align="center"><img src="overlay/icon.jpg" width="88" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Nintendo Switch 全场景录屏，无固定时长限制。<br>视频直接保存到 SD 卡，无需电脑或采集卡。</p>
<p align="center"><a href="README.md">English</a> · <b>简体中文</b> · <a href="https://github.com/do-kiss/OmniRec/releases">下载与更新</a> · <a href="BUILD.md">构建与测试</a> · <a href="https://github.com/do-kiss/OmniRec/issues">反馈问题</a></p>

<p align="center"><a href="assets/readme/omnirec-record-save.gif"><img src="assets/readme/omnirec-record-save.gif" width="720" alt="红圈标出截图键。长按开始录制，再次长按停止并保存。"></a></p>

在任意界面**长按截图键 1.5 秒**开始录制，**双击**暂停或继续，再次长按即可停止并保存。屏幕角落的计时胶囊默认不会录入视频。

## 安装与首次录制

1. 确认主机已安装 [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) 和 [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay)。从 [Releases](https://github.com/do-kiss/OmniRec/releases) 下载适配的安装包，将其中的 `atmosphere`、`switch` 和 `config` 文件夹合并到 SD 卡根目录。
2. 启动主机，在 Ultrahand 中打开 **OmniRec**。如果「后台模块」显示关闭，选中后按 **A** 启动。在同一行按 **Y** 可切换开机自启，新安装时默认开启。
3. 选中「开始录制」并**长按 A 键 0.8 秒**。默认倒计时 3 秒后开始录制。录制期间，在首页**长按 X 键 0.5 秒**即可暂停或继续。
4. 选中「停止并保存」并长按 **A**。保存后按 **X** 查看上次录制的信息，或按 **→** 浏览所有录像。视频保存在 `sdmc:/OmniRec/`。

<table>
  <tr><th width="50%">录制首页</th><th width="50%">定时停止</th></tr>
  <tr>
    <td><a href="assets/readme/ready.jpg"><img src="assets/readme/ready.jpg" alt="待机时显示录制规格、截图键快捷方式和关闭的定时停止选项"></a></td>
    <td><a href="assets/readme/stop-timer.jpg"><img src="assets/readme/stop-timer.jpg" alt="选中 5 分钟定时，下方有五个预设和三个自定义时长"></a></td>
  </tr>
</table>

### 定时停止

录制前打开「定时停止」。按 **X** 在五个预设和三个自定义时长之间切换，也可以直接点选。按 **← / →** 选择时、分、秒，按 **↑ / ↓** 调整数值。选中自定义项后，修改的时长会自动保存。

定时时长可设为 **1 秒至 4 小时**。按 **A** 应用，按 **Y** 关闭定时。定时只计算实际录制时长，暂停期间不会倒数。

录制时，「定时剩余」显示距离自动停止并保存还有多久。「可用空间」后的时间则按当前平均码率估算 SD 卡还能录多久。

### 取消倒计时

倒计时期间，松开截图键后**再次长按**。按住 0.5 秒后倒计时会暂停。继续按满设定时长即可取消，提前松开则继续倒数。

<p align="center"><a href="assets/readme/omnirec-countdown-cancel.gif"><img src="assets/readme/omnirec-countdown-cancel.gif" width="720" alt="倒计时期间再次长按红圈标出的截图键，画面中央显示已取消。"></a></p>

## 截图键与快捷键

| 默认操作 | 效果 |
| --- | --- |
| 单击截图键 | 保存系统截图 |
| 双击截图键 | 暂停或继续录制 |
| 三击截图键 | 保存系统回放，需要游戏支持 |
| 长按截图键 1.5 秒 | 开始录制，或停止并保存 |
| 倒计时中再次长按截图键 | 取消录制 |

打开「录制设置 → 快捷键」，可以分别设置「开始 / 停止」「暂停 / 继续」和「保存回放」。

<table>
  <tr><th width="50%">快捷键分配</th><th width="50%">开始 / 停止</th></tr>
  <tr>
    <td><a href="assets/readme/shortcut.jpg"><img src="assets/readme/shortcut.jpg" alt="三项截图键快捷方式，连击间隔为 180 毫秒"></a></td>
    <td><a href="assets/readme/shortcut-trigger.jpg"><img src="assets/readme/shortcut-trigger.jpg" alt="长按截图键 1.5 秒触发，也可改用组合键"></a></td>
  </tr>
</table>

- **触发方式**　按 **A** 在「关闭」「按下」「长按」之间切换。「按下」可选组合键、双击截图键或三击截图键。「长按」可选截图键或组合键，时长可设为 0.5–3 秒。
- **连击间隔**　默认 **180 毫秒**，可在 100–400 毫秒之间调整。间隔越长，单击截图的等待时间也越长。

> **卸载前请先恢复截图键。** 使用截图键作为快捷键时，OmniRec 会临时将系统按键映射设为「无效」，再直接读取按键。若系统提示按键分配改变，继续使用时请保留当前映射。卸载前请连接手柄，关闭「后台模块」，确认截图键已恢复后再移除插件。

## 浏览与管理录像

在首页按 **→** 打开「录制记录」，按 **←** 返回。录制期间也能管理之前的录像，当前录像保存后才会出现在列表里。

<table>
  <tr><th width="50%">按日期浏览录像</th><th width="50%">查看实际视频和音频参数</th></tr>
  <tr>
    <td><a href="assets/readme/recordings.jpg"><img src="assets/readme/recordings.jpg" alt="按日期浏览录像"></a></td>
    <td><a href="assets/readme/video-details.jpg"><img src="assets/readme/video-details.jpg" alt="查看实际视频和音频参数"></a></td>
  </tr>
</table>

录像按开始日期分组。同一次录制的所有分段显示为一条记录，在原目录中改名也不会拆散分组。按 **A** 可查看起止时间、文件大小、分辨率、帧数、平均帧率、码率和音频参数。旧录像可能需要一些时间读取，分段录像会列出各段文件名和大小。

如果某条记录显示「录制中断」，请等待录制和保存结束，再进入详情选择「恢复副本」。OmniRec 会尝试将可读取的内容另存为副本，保留原文件。

| 按键 | 操作 |
| --- | --- |
| **L** | 第二行在文件名和时长之间切换。默认显示文件名，分段录像显示第一段 |
| **R** | 右上角在大小和时长之间切换，默认显示大小 |
| **ZL** | 点按切换勾选状态，按住并上下移动可连续勾选或取消 |
| **Y** / **B** | 按 Y 全选，再按一次取消全选。按 B 清空选择 |

**删除录像**　长按 **ZR** 0.8 秒，选中的录像会飞向垃圾桶。保持按住 **ZR** 并按 **A** 永久删除，确认前松开 **ZR** 即可取消。未勾选时只删除当前条目。删除一条分段录像会同时删除它的所有分段。

<details>
<summary>查看删除操作演示</summary>

<p align="center"><a href="assets/readme/demo.gif"><img src="assets/readme/demo.gif" width="720" alt="OmniRec 实机演示，从录制首页切换到录制记录，长按 ZR 并确认删除录像"></a></p>

</details>

## 画面、声音与录制内容

在「录制设置」中选择画质、音频和要录入视频的内容。录制期间可以浏览设置，停止录制后即可修改。

<table>
  <tr><th width="50%">画面与声音</th><th width="50%">录制内容可见性</th></tr>
  <tr>
    <td><a href="assets/readme/video.jpg"><img src="assets/readme/video.jpg" alt="高画质，分辨率上限 1080p，帧率上限 60 FPS，已开启音频"></a></td>
    <td><a href="assets/readme/visibility.jpg"><img src="assets/readme/visibility.jpg" alt="六项可见性开关中只关闭了录制胶囊"></a></td>
  </tr>
</table>

- **画面**　使用硬件 H.264 编码，提供三档画质。分辨率上限可选 720p 或 1080p，帧率上限可选 30 或 60 FPS。实际规格取决于画面来源和可用资源。
- **录制音频**　开启后录入 48 kHz、16 位双声道无损 PCM 音频。
- **录制内容可见性**　六个开关只影响成片。例如录制插件教程时，可以让观众看到 OmniRec 的操作过程，同时把计时胶囊留在自己的屏幕上。

| 屏幕上的内容 | 默认是否录入 |
| --- | --- |
| Ultrahand 与其他叠加层 | 开启，共用一个开关 |
| OmniRec 界面 | 开启 |
| 录制胶囊 | 关闭 |
| 音量条、快捷设置、电源菜单 | 开启，三项可分别设置 |

## 视频格式与文件命名

<table>
  <tr><th width="50%">录制与保存</th><th width="50%">文件名预览</th></tr>
  <tr>
    <td><a href="assets/readme/saving.jpg"><img src="assets/readme/saving.jpg" alt="录制设置中视频格式为 MKV，运行日志已关闭"></a></td>
    <td><a href="assets/readme/naming.jpg"><img src="assets/readme/naming.jpg" alt="按开始时间命名，选择标准格式并开启 OmniRec 前缀"></a></td>
  </tr>
</table>

- **视频格式**　支持 MKV（默认）和 MP4。保存 MKV 时会写入时长和关键帧索引，便于播放器显示进度和拖动定位。
- **文件命名**　可按开始时间、结束时间、视频时长或起止时间命名。标准、简洁、完整三种格式均可预览，OmniRec 前缀可关闭。例如 `OmniRec-Start-20261227-012752.mkv`。
- **自动分段**　切回 HOME 时，OmniRec 会等待新画面的关键帧。编码参数兼容时继续写入同一文件，参数变化或单个文件达到约 3 GiB 时会分段。只有实际分段后才添加序号。

## 视觉与体感

打开「录制设置 → 视觉与体感」，可以调整倒计时、录制胶囊、手柄震动和 HOME 键灯光。

<table>
  <tr><th width="50%">屏幕提示</th><th width="50%">手柄反馈</th></tr>
  <tr>
    <td><a href="assets/readme/indicators.jpg"><img src="assets/readme/indicators.jpg" alt="倒计时 3 秒，透明度 20%，胶囊位于右上角，透明度 35%"></a></td>
    <td><a href="assets/readme/controller-feedback.jpg"><img src="assets/readme/controller-feedback.jpg" alt="自定义九个场景的震动与灯效，包括暂停录制、暂停中和继续录制"></a></td>
  </tr>
</table>

在「屏幕提示」中，倒计时可设为 1–5 秒或关闭。录制胶囊可放在顶部或底部的左、中、右六个位置，也可关闭。倒计时和胶囊的透明度可分别调整。倒计时期间收起菜单，屏幕上的悬浮提示会接着倒数。

### 手柄反馈

选中「手柄反馈」后按 **A**，可以依次切换三种模式。

| 模式 | 效果 |
| --- | --- |
| **默认** | 倒计时每秒提示一次，录制时 HOME 键亮起呼吸灯，暂停时缓慢闪烁。 |
| **自定义** | 分别调整九个场景的震动与灯效。切换到其他模式时保留自定义参数。 |
| **关闭** | 关闭手柄震动与 HOME 键灯效，屏幕提示保持原有设置。 |

<details>
<summary><b>试试倒计时反馈</b></summary>

1. 开启倒计时，将「手柄反馈」切换到「自定义」，进入「录制倒计时」。
2. 在「触发方式」中选择「仅开始时」或「每秒」。下图设为「仅开始时」，搭配 **50%** 强度的「短震」和 HOME 键「单闪」。
3. 按 **Y** 同时预览倒计时圆环、震动和灯效，再按一次即可从头预览。「默认」模式也支持预览。

<p align="center"><a href="assets/readme/countdown-feedback.jpg"><img src="assets/readme/countdown-feedback.jpg" width="720" alt="仅在倒计时开始时触发，短震强度为 50%，HOME 键单闪"></a></p>

选择「每秒」后，3 秒倒计时会在 **3、2、1** 各提示一次。收到第一帧画面时，再触发单独设置的「录制开始」反馈。

</details>

## 文件位置与排查

| SD 卡路径 | 内容 |
| --- | --- |
| `/OmniRec/` | MKV 或 MP4 录像 |
| `/config/OmniRec/config.ini` | 录制、快捷键、视觉与体感、命名与列表偏好 |
| `/config/OmniRec/lang/` | 14 种语言，跟随 Ultrahand |
| `/config/OmniRec/log/` | 可选运行日志，每次启动模块按本地时间单独命名 |

<details>
<summary><b>后台无法启动，或关闭后内存没有立即恢复</b></summary>

OmniRec 与 Switch Frame Tap 使用同一采集服务，请只运行其中一套，并关闭另一套的自启动。

标题栏显示系统内存池的剩余容量。关闭后台时，已有游戏或系统连接可能仍在使用采集服务。核心会继续转发请求，等连接释放后再退出。可先保存游戏进度并正常关闭游戏。

</details>

<details>
<summary><b>播放 MP4 录像时没有声音</b></summary>

部分播放器不支持 MP4 中的 PCM 音轨。已有录像可换用支持该音轨的播放器播放，后续录制也可以选择 MKV。

</details>

<details>
<summary><b>如何记录并反馈问题</b></summary>

运行日志默认关闭。在「录制设置 → 调试 → 运行日志」开启后复现问题。提交 [Issue](https://github.com/do-kiss/OmniRec/issues) 时，请附上系统、Atmosphère、Ultrahand 和 OmniRec 版本，注明录制规格、使用场景与复现步骤。分享日志前请移除个人信息。

</details>

## 作者与致谢

**忘忧 / dokiss** · [GNU GPL v2](LICENSE) · [构建与测试](BUILD.md)

采集核心及内存辅助代码改编自 Tomas Uribe 的 [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap)。界面使用 [libultrahand](https://github.com/ppkantorski/libultrahand)，后台开关和内存显示参考并改编自 [ovl-sysmodules](https://github.com/ppkantorski/ovl-sysmodules)。更多来源与许可见 [NOTICE](NOTICE)。
