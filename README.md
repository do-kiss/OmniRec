<p align="center"><img src="overlay/icon.jpg" width="96" alt="OmniRec"></p>
<h1 align="center">OmniRec</h1>
<p align="center">在 Nintendo Switch 上录制游戏与 HOME 菜单，直接保存到 SD 卡。</p>
<p align="center"><b>简体中文</b> · <a href="README.en.md">English</a> · <a href="BUILD.md">构建与测试</a> · <a href="LICENSE">GPLv2</a></p>

OmniRec 是为 Atmosphère 和 Ultrahand 开发的本地录屏插件。长按快捷键即可开始录制，再次长按停止并保存。录制过程中可以关闭菜单，通过屏幕边缘的计时胶囊查看进度。无需连接电脑或采集卡。

**开发版 0.9.29** 面向 Switch 系统 23.6.0、Atmosphère 1.12.3。不同游戏和系统界面的采集情况可能不同。重要录制前，请先录一段带声音的短片，确认回放正常。

## 能录什么

- **长时间录制**　使用硬件 H.264 编码，可选 720p 或 1080p、30 或 60 FPS 上限和三档画质。实际规格取决于画面来源和系统资源。
- **跨界面录制**　从游戏返回 HOME 时，采集会等待新画面的关键帧。编码参数兼容时继续写入同一文件。参数变化或文件达到约 3 GiB 时会分段，同次录制在列表中归为一条。
- **声音与格式**　默认保存为 MKV，也可在「录制设置 → 录制与保存 → 视频格式」选择分片 MP4。开启录音时使用 48 kHz 双声道 PCM。部分播放器不支持 MP4 中的 PCM 音轨，遇到无声问题可换用 MKV。
- **录制提示**　倒计时默认 3 秒，可关闭或设置为 1 至 5 秒。胶囊有六个位置，也可以关闭。倒计时与胶囊的透明度可分别调整。
- **录制记录**　按录制开始日期分组，显示起止时间、时长和大小。可以在录制时管理以前的视频，当前录制的所有分段会暂时隐藏。

## 安装

1. 确认 [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) 与 [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay) 已正常运行。OmniRec 自带采集核心，无需安装 Switch Frame Tap。两者会占用同一采集服务，请只启用其中一套。
2. 按[构建说明](BUILD.md)生成安装目录。GitHub 的源码 ZIP 不能直接复制到 SD 卡使用。
3. 停止录制，备份配置后关机。将安装目录里的 `atmosphere`、`config`、`switch` 合并到 SD 卡根目录。请确认隐藏目录 `switch/.overlays/` 也已复制。
4. 启动系统，从 Ultrahand 打开 **OmniRec**，核对左上角和后台模块的版本。若后台已关闭，选中「后台模块」按 **A** 开启。

安装目录仅为启动器提供 `boot2.flag`。如果之前关闭了自启动，覆盖更新后请再次检查。升级时请一起替换三个模块、界面和语言文件。请勿在录制、保存或系统运行时拔卡。

## 常用操作

| 位置 | 按键 | 操作 |
| --- | --- | --- |
| 首页录制按钮 | 长按 A 0.8 秒 | 开始录制或停止并保存 |
| 菜单外 | 默认长按 ZL + ZR + ↓ 1.5 秒 | 切换录制，可在设置中更改 |
| 倒计时中 | 松开后再次长按 | 按满 0.5 秒暂停倒计时，继续按满触发时长取消，提前松开则继续 |
| 后台模块 | A / Y | 切换当前运行状态 / 切换开机自启 |
| 首页与录制记录 | → / ← | 前往录制记录 / 返回首页 |
| 录制记录 | ZL / A | 切换时长与文件名 / 查看详情 |
| 选中的录像 | 长按 ZR 0.8 秒，保持并按 A | 永久删除整条录像及其分段。确认前松开 ZR 可取消 |

菜单内开始录制时，倒计时留在首页。手动关闭菜单后，悬浮提示会接续显示。设置中的文件命名规则支持开始时间、结束时间、视频时长和起止时间。只有实际分段后才会添加序号。

## 文件与排查

| SD 卡路径 | 用途 |
| --- | --- |
| `/OmniRec/` | 录像。通过内部标识识别，同一目录内改名不影响分组 |
| `/config/OmniRec/config.ini` | 录制、快捷键、提示、命名与列表偏好 |
| `/config/OmniRec/lang/` | 14 种语言，跟随 Ultrahand |
| `/config/OmniRec/launcher.txt`、`log.txt` | 启动器与采集核心日志 |

**关闭后台后内存没有马上恢复？** 标题显示的是系统内存池剩余容量。已有游戏或系统连接尚未释放时，核心会继续转发请求，连接清空后再退出。可先保存游戏进度并正常关闭游戏。长期存在的系统连接可能需要重启才能释放。

**提示采集冲突？** 关闭占用采集服务的模块及其自启动，再重启系统。只在 SD 卡上保留另一套插件的文件通常不会造成冲突。

遇到问题请在 [Issues](https://github.com/do-kiss/OmniRec/issues) 提供系统、Atmosphère、Ultrahand 和 OmniRec 版本、使用场景、录制规格及复现步骤。请先删除日志中的个人信息。

## 作者与致谢

**忘忧 / dokiss** · [GPLv2](LICENSE)

采集核心和内存辅助代码改编自 Tomas Uribe 的 [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap)。界面使用 [libultrahand](https://github.com/ppkantorski/libultrahand)，后台开关和内存显示参考并改编自 [ovl-sysmodules](https://github.com/ppkantorski/ovl-sysmodules)。其余来源及授权见 [NOTICE](NOTICE)。
