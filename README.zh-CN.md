<p align="center"><img src="overlay/icon.jpg" width="88" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">Nintendo Switch 全场景录屏，无固定时长限制。<br>视频直接保存到 SD 卡，无需电脑或采集卡。</p>
<p align="center"><a href="README.md">English</a> · <b>简体中文</b> · <a href="https://github.com/do-kiss/OmniRec/releases">下载与更新</a> · <a href="BUILD.md">构建与测试</a> · <a href="https://github.com/do-kiss/OmniRec/issues">反馈问题</a></p>

<p align="center"><a href="assets/readme/omnirec-record-save.gif"><img src="assets/readme/omnirec-record-save.gif" width="720" alt="红圈标出截图键。长按开始录制，再次长按停止并保存。"></a></p>

在任何界面**长按截图键 1.5 秒**，倒计时结束后开始录制。再次长按即可停止并保存。屏幕角落的计时胶囊默认不会录入视频。

## 安装与首次录制

1. 确认主机已安装 [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) 和 [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay)。从 [Releases](https://github.com/do-kiss/OmniRec/releases) 查看系统兼容性并下载适配的安装包，将其中的 `atmosphere`、`switch` 和 `config` 合并到 SD 卡根目录。
2. 启动主机，在 Ultrahand 中打开 **OmniRec**。如果「后台模块」显示关闭，选中后按 **A** 启动。按 **Y** 可单独切换开机自启，安装包默认开启。
3. 长按截图键，或在 OmniRec 首页选中「开始录制」并**长按 A 键 0.8 秒**。默认倒计时 3 秒，计时胶囊出现后就开始录制了。
4. 再次长按截图键，或在首页选中「停止并保存」并长按 A 键。出现「已保存」后，在首页按 **→** 查看录像。视频保存在 `sdmc:/OmniRec/`。

| 待机时查看录制规格和快捷键 | 录制中查看实际帧率和预计可录时长 |
| :---: | :---: |
| [![待机时查看录制规格和快捷键](assets/readme/ready.jpg)](assets/readme/ready.jpg) | [![录制中查看实际帧率和预计可录时长](assets/readme/recording.jpg)](assets/readme/recording.jpg) |

录制时，「可用空间」后的时间按当前平均码率估算，会随画面变化。

### 取消倒计时

倒计时期间，松开截图键后**再次长按**。按住 0.5 秒后倒计时会暂停。继续按满设定时长即可取消，提前松开则继续倒数。

<p align="center"><a href="assets/readme/omnirec-countdown-cancel.gif"><img src="assets/readme/omnirec-countdown-cancel.gif" width="720" alt="倒计时期间再次长按红圈标出的截图键，画面中央显示已取消。"></a></p>

## 浏览与管理录像

在首页按 **→** 打开「录制记录」，按 **←** 返回。录制期间也能管理之前的录像，当前录像保存后才会出现在列表里。

| 按日期浏览录像 | 查看实际视频和音频参数 |
| :---: | :---: |
| [![按日期浏览录像](assets/readme/recordings.jpg)](assets/readme/recordings.jpg) | [![查看实际视频和音频参数](assets/readme/video-details.jpg)](assets/readme/video-details.jpg) |

录像按开始日期分组。同一次录制的所有分段显示为一条记录，在原目录中改名也不会拆散分组。按 **A** 可查看起止时间、文件大小、分辨率、帧数、平均帧率、码率和音频参数。旧录像可能需要一些时间读取，分段录像会列出各段文件名和大小。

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

## 截图键与快捷键

| 默认操作 | 效果 |
| --- | --- |
| 单击截图键 | 保存系统截图 |
| 双击截图键 | 保存系统回放，需要游戏支持 |
| 长按截图键 1.5 秒 | 开始录制，或停止并保存 |
| 倒计时中再次长按截图键 | 取消录制 |

在「录制设置 → 快捷键」中可改用组合键，或将长按时长调到最左端关闭快捷键。选用截图键时，保存回放可设为双击、三击或禁用。连击间隔默认 **180 ms**，可在 100–400 ms 之间调整。间隔越长，单击截图的等待时间也越长。

<p align="center"><a href="assets/readme/shortcut.jpg"><img src="assets/readme/shortcut.jpg" width="720" alt="快捷键设置，长按触发时长为 1.5 秒，双击间隔为 180 毫秒"></a></p>

> **卸载前请先恢复截图键。** 使用截图键作为快捷键时，后台会临时把系统按键映射设为“无效”，再由 OmniRec 识别按键。若系统提示按键分配改变，继续使用时请保留当前映射。卸载前请连接手柄，改用组合键或关闭后台模块，确认截图键已恢复后再移除插件。

## 决定哪些内容入镜

在「录制设置 → 录制内容可见性」中，六个开关只影响成片。比如做插件教程时，可以让观众看到 OmniRec 的操作过程，同时把计时胶囊留在自己的屏幕上。

| 屏幕上的内容 | 默认是否录入 |
| --- | --- |
| Ultrahand 与其他叠加层 | 开启，共用一个开关 |
| OmniRec 界面 | 开启 |
| 录制胶囊 | 关闭 |
| 音量条、快捷设置、电源菜单 | 开启，三项可分别设置 |

<p align="center"><a href="assets/readme/visibility.jpg"><img src="assets/readme/visibility.jpg" width="720" alt="六项可见性开关，默认开启五项"></a></p>

## 视觉与体感

打开「录制设置 → 视觉与体感」，可以调整屏幕提示、手柄震动和 HOME 键灯光。

<p align="center"><a href="assets/readme/indicators.jpg"><img src="assets/readme/indicators.jpg" width="720" alt="录制设置中选中「视频格式」下方的「视觉与体感」"></a></p>

在「屏幕提示」中，倒计时可设为 1–5 秒或关闭。录制胶囊可放在顶部或底部的左、中、右六个位置，也可关闭。倒计时和胶囊的透明度可分别调整。倒计时期间收起菜单，屏幕上的悬浮提示会接着倒数。

### 手柄反馈

选中「手柄反馈」后按 **A**，依次切换「默认」「自定义」「关闭」。默认模式下，倒计时每秒提示一次，录制时 HOME 键亮起呼吸灯，暂停时缓慢闪烁。进入各场景按 **Y** 可以预览默认效果。切换到「自定义」后即可分别调整各场景的震动和灯效。切换模式会保留自定义参数。

<p align="center"><a href="assets/readme/controller-feedback.jpg"><img src="assets/readme/controller-feedback.jpg" width="720" alt="六种手柄反馈场景的配置示例，录制中使用呼吸灯效"></a></p>

### 试试倒计时反馈

1. 开启倒计时，将「手柄反馈」切换到「自定义」，进入「录制倒计时」。选中「触发方式」，按 **A** 在「仅开始时」和「每秒」之间切换。
2. 震动和灯效可以单独使用，也可以组合。下图示例使用 60% 强度的「短震」搭配「心跳」灯效。
3. 在这个页面的任意位置按 **Y**，即可同时预览倒计时圆环、震动和灯效，不会开始录制。再次按 **Y** 可从头预览。

<p align="center"><a href="assets/readme/countdown-feedback.jpg"><img src="assets/readme/countdown-feedback.jpg" width="720" alt="倒计时设置为每秒触发，短震强度为 60%，灯效为心跳，底栏显示 Y 预览"></a></p>

选择「每秒」后，3 秒倒计时会在 **3、2、1** 各提示一次。收到第一帧画面时，再触发单独设置的「录制开始」反馈。

## 画质、格式与文件名

<p align="center"><a href="assets/readme/video.jpg"><img src="assets/readme/video.jpg" width="720" alt="高画质、1080p、60 FPS 上限及音频开关"></a></p>

- **画面**　使用硬件 H.264 编码，提供三档画质。分辨率上限可选 720p 或 1080p，帧率上限可选 30 或 60 FPS。实际规格取决于画面来源和可用资源。
- **声音与格式**　支持 MKV（默认）和 MP4，可选录制 48 kHz、16 位双声道无损 PCM 音频。MKV 保存时写入时长和关键帧索引，便于播放器显示进度和拖动定位。

<p align="center"><a href="assets/readme/naming.jpg"><img src="assets/readme/naming.jpg" width="720" alt="文件名预览、命名依据、格式与前缀开关"></a></p>

- **文件名**　可按开始时间、结束时间、视频时长或起止时间命名。标准、简洁、完整三种格式均可预览，OmniRec 前缀可关闭。例如 `OmniRec-Start-20261227-012752.mkv`。
- **自动分段**　切回 HOME 时，录制会等待新画面的关键帧。编码参数兼容时继续写入同一文件，参数变化或单个文件达到约 3 GiB 时会分段。只有实际分段后才添加序号。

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
