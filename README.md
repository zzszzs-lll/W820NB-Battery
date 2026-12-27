# W820NB Battery

在一个 Windows 托盘图标里查看电量、切换降噪和管理耳机设置。支持漫步者 **W820NB 双金标版** 和 **AirPods Pro 2**。

[下载 W820NB.exe](https://github.com/zzszzs-lll/W820NB-Battery/releases/latest/download/W820NB.exe) · [版本说明与校验值](https://github.com/zzszzs-lll/W820NB-Battery/releases/latest) · Windows x64

## 先选需要的功能

| 耳机 | 需要的功能 | 安装方式 |
| --- | --- | --- |
| W820NB 双金标版 | 电量、主动降噪、环境声、游戏模式、音效、定时关机等 | 直接运行 `W820NB.exe` |
| AirPods Pro 2 | 估算电量、佩戴状态、播放控制、摘耳暂停 | 直接运行 `W820NB.exe`，电量和佩戴状态取决于能否收到低功耗蓝牙广播 |
| AirPods Pro 2 | 精确电量、聆听模式、对话感知和更多设置 | 另装 [WPods](https://github.com/FPNDev/wpods/releases/tag/v0.4.5)，日常只保留它的后台服务 |

在 Windows 蓝牙设置中配对并连接耳机，再运行 `W820NB.exe`。程序只显示托盘图标，无主窗口，不添加开机启动项。首次使用漫步者时请保留默认蓝牙名称 `EDIFIER W820NB 双金标版`。

**左键刷新，悬停看详情，右键打开菜单。** 两款耳机都已连接时，选择「查看 AirPods Pro 2」或「查看 W820NB」切换当前控制的耳机。切换菜单不会更改 Windows 音频输出。

## AirPods Pro 2 使用方法

- **看电量**　托盘显示左右耳中较低的值。悬停或右键可分别查看左右耳和充电盒。普通蓝牙广播按 10% 分档。充电盒显示「上次」时是历史读数，显示「未上报」时可将耳机放回盒内并开盖靠近电脑。
- **切换降噪**　按下方步骤启用 WPods 服务，戴好双耳，右键选择「聆听模式」下的「主动降噪」「通透」「自适应」或「关闭」。耳机确认后，菜单会勾选当前模式。
- **调整偏好**　「对话感知」在右键菜单中。「更多设置」里可以调整单耳降噪、个性化音量、按压速度、按住时长和提示音量。程序默认按耳机记住已确认的设置，重连时只恢复有差异的项目。可在此取消勾选「自动恢复上次配置」。
- **摘耳暂停**　将 AirPods 设为 Windows 默认媒体输出，使用支持系统媒体控制的播放器。摘下耳机可暂停播放，戴回不会自动播放。右键可关闭此功能。

本项目用 **AirPods Pro 2 USB-C 版** 实测了电量、佩戴状态和主动降噪、通透、自适应三种模式切换。程序也识别 Lightning 版，尚未实机验证。具体选项取决于耳机和固件上报的能力。

## 安装 WPods 并只保留后台服务

本项目不捆绑 WPods 或驱动。以下步骤适用于已验证的 [WPods v0.4.5](https://github.com/FPNDev/wpods/releases/tag/v0.4.5)。

> [!IMPORTANT]
> WPods 需要 **Windows 10 2004 或更新版本，或 Windows 11，均为 x64**，安装时需要管理员权限。缺少 .NET 10 桌面运行时或 Microsoft Edge WebView2 运行时时，安装器需要联网下载。无需开启测试模式或关闭安全启动。
>
> WPods 会通过 WinUSB 接管整台电脑的蓝牙适配器，安装 usbip-win2 驱动并向 Windows 提供虚拟蓝牙适配器。安装期间蓝牙键鼠和耳机可能暂时断开，建议备好有线输入设备。上游曾收到蓝屏报告，v0.4.5 已针对疑似原因做了处理。安装前请查看[适配器兼容性和系统改动](https://github.com/FPNDev/wpods#before-you-install)及[版本说明](https://github.com/FPNDev/wpods/releases/tag/v0.4.5)。

1. 在 [WPods 发布页](https://github.com/FPNDev/wpods/releases/tag/v0.4.5) 下载 `WPods-Setup.exe`，阅读安装条款。若同意，继续安装，取消勾选「Start WPods when I sign in」，按提示重启。
2. 首次打开 WPods，按欢迎页提示完成设置，确认 AirPods 已连接电脑。使用原生麦克风时，在 WPods 中保持「禁用免提模式（Disable Hands-Free mode）」关闭。
3. 右键 **WPods 自己的托盘图标**，选择「Quit WPods」退出客户端。点窗口右上角的 × 只会把它收进托盘。保留 `WPodsService` 运行，不要卸载 WPods。
4. 运行 `W820NB.exe`，等几秒再右键查看「聆听模式」。之后只在需要电量或控制功能时打开托盘即可。

**语音输入**　通话或游戏里请选择 Windows 的「耳机 (AirPods Pro)」或系统默认输入。仅运行 WPods 后台服务时，`Headset (A2DP, AirPods Pro)` 缺少客户端提供的音频，可能只有静音。使用原生蓝牙麦克风时，耳机可能切换到通话音质。

从 v1.4.1 起，托盘连上 WPods 并确认同一副 AirPods 的原生麦克风可用后，会请求服务撤下这副耳机闲置的 A2DP 虚拟麦克风。此设置在托盘退出后仍生效。若虚拟麦克风正在使用，程序会等它空闲后再试。程序不设置 Windows 默认输入输出。重新使用 WPods 客户端时，它可以再次注册虚拟麦克风。

**没有「聆听模式」时**，先确认 AirPods 已连接这台电脑，再检查任务管理器中已无 `WPods.exe`、服务 `WPodsService` 正在运行。两个客户端会争用同一个控制通道。按菜单提示选择「重新连接控制服务」或「刷新电量」。如果要换回 WPods 客户端，先从本程序的托盘菜单选择「退出程序」。

如需恢复原蓝牙驱动，请按 [WPods 官方卸载说明](https://github.com/FPNDev/wpods#uninstall)操作。卸载后仍可使用本程序的蓝牙广播电量显示和漫步者控制。

## 本地配置与源码

设置保存在当前用户的 `HKEY_CURRENT_USER\Software\W820NB-Battery` 下。升级时先在托盘退出旧版，再替换 EXE。

在已配置 MSYS2 UCRT64 工具链的 PowerShell 中运行 `.\build.ps1` 编译，运行 `.\build.ps1 -Test` 执行离线测试。

本项目为独立开发的非官方工具，采用 [Apache-2.0](LICENSE) 许可。[图标许可](assets/LICENSE-tray.txt) · [漫步者协议参考](https://github.com/wh201906/mEDIFIER/blob/main/doc/KnownCommands/W820NB_Double_Gold.txt) · [LibrePods](https://github.com/librepods-org/librepods) · [WPods 服务通信协议](https://github.com/FPNDev/wpods/blob/v0.4.5/src/WPods.Service/Protocol.cs)
