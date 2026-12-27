<div align="center">

<img src="app/PrismDock.png" width="112" alt="PrismDock 图标">

# PrismDock

### 按下 Win + D，把常用应用和文件带回桌面

**Windows x64 · 原生任务栏共存 · 实时玻璃折射 · ZIP 便携版 · MIT 开源**

<p>
  <a href="https://github.com/Qrzzzz/PrismDock/releases/latest"><strong>下载最新版</strong></a> ·
  <a href="./docs/releases/v1.2.2.md">发布说明</a> ·
  <a href="#features">主要功能</a> ·
  <a href="./docs/BUILD.md">本地开发</a> ·
  <a href="https://github.com/Qrzzzz/PrismDock/issues">反馈问题</a>
</p>

[![Windows x64](https://github.com/Qrzzzz/PrismDock/actions/workflows/windows.yml/badge.svg)](https://github.com/Qrzzzz/PrismDock/actions/workflows/windows.yml)
[![Release](https://img.shields.io/github/v/release/Qrzzzz/PrismDock?color=578ae8)](https://github.com/Qrzzzz/PrismDock/releases/latest)
[![License](https://img.shields.io/github/license/Qrzzzz/PrismDock)](./LICENSE)

</div>

PrismDock 是一款独立的 Windows 悬浮程序坞。你可以把常用软件、项目文件夹和快捷方式放在一起，切换已有窗口，或者从分隔线后面找回刚用过的项目。它保留原生任务栏，不预留工作区，应用仍可正常最大化。

![PrismDock 在格纹测试窗口上的实机 GPU 输出](docs/live-surface.png)

*1.0.0 实机格纹演示。下方的[设置窗口](#settings-preview)和[折射对照](#glass)来自 1.1.0。*

## 📦 下载与安装

**[下载 PrismDock 1.2.2 · Windows x64 便携版](https://github.com/Qrzzzz/PrismDock/releases/download/v1.2.2/PrismDock-1.2.2-win-x64.zip)**

1. 解压到当前用户可写的文件夹，双击 `PrismDock.exe`。无需管理员权限，开机启动默认关闭。
2. 按 **Win + D** 返回桌面。默认模式下，当你切换到应用窗口时，程序坞会自动收起。
3. 单击系统托盘中的四色图标进入设置。也可以再次运行 `PrismDock.exe`。右键托盘图标可添加项目、切换模式或退出。

**从旧版升级**　右键托盘图标退出旧版，备份同目录的 `PrismDock.ini`，再把新版解压到原目录。保留这个文件和原来的程序路径，即可沿用固定项、黑名单、显示参数和开机启动设置。若要换目录，先在旧版关闭开机启动，迁移配置后在新版重新开启。

**系统兼容性**　面向 Windows 10 22H2 和 Windows 11 x64。设置窗口的原生亚克力需要 Windows 11 22H2 或更新版本及系统透明效果。当前主要在 Windows 11 单屏环境实测。Windows 10、混合 DPI 多屏和高刷新率仍需更多设备验证。详见[验收记录](docs/VALIDATION.md)。

<a id="features"></a>

## ✨ 主要功能

### 决定程序坞何时出现

| 模式 | 使用体验 |
| --- | --- |
| 仅在桌面显示（默认） | 只看前台焦点。即使普通应用没有挡住程序坞，它也会收起，鼠标触边不会唤出。 |
| 智能隐藏 | 窗口覆盖程序坞时收起，遮挡解除后恢复。可开启停靠边中央触边唤出。 |
| 始终显示 | 在普通窗口前保持可见。检测到当前屏幕的前台全屏窗口时自动隐藏。 |

### 整理常用项目

- **固定与排序**　从托盘菜单添加项目，或切到“始终显示”后从资源管理器拖入。图标会让出插入位置。拖出松手可取消固定，至少保留一项。
- **应用选择器**　支持搜索和跨搜索多选。默认收起常见系统工具、重复项、帮助和卸载入口，找不到时可勾选“显示全部”。
- **最近使用**　分隔线后默认显示 3 项，优先显示本次会话切换过的应用和文件夹，再用已打开窗口补足。在「设置 → 应用与文件」分别调整总数和文件与文件夹的合计上限。例如总数 5、上限 3 时，最多出现 3 个文件或文件夹，其余位置由可用应用补足。上限为 0 时只显示应用，总数为 0 时关闭最近使用。固定项不占用这些位置。右键可固定或加入黑名单，退出后清除最近记录。
- **回收站**　拖入本地文件，看到“松开以移入回收站”后松手并确认。拖入提示可独立关闭。隐藏桌面回收站会在 PrismDock 内保留回收站，恢复桌面图标后可取消固定。卸载前请恢复桌面图标。

### 操作窗口

悬停运行中的应用图标可查看窗口缩略图。停在缩略图上可临时查看对应窗口，移开后收起，单击才切换窗口。再次单击当前应用的单窗口图标可最小化支持该操作的窗口。单击多窗口图标打开选择器，可用方向键或 Tab 切换、Enter 确认、Esc 关闭。右键可以新建、最小化、还原或关闭窗口，也可修改固定项名称和图标。

预览面板采用半透明深色背景，切换图标时交叉淡化。文件夹优先显示名称，遇到同名目录时才补充父目录，仍有重名时保留更长路径。单击固定的文件夹会优先定位到对应窗口。Windows 11 同一窗口里的多个标签页仍共用一个预览。

**实验室 · 窗口收放动画（Genie Beta）**　默认关闭。在「设置 → 实验室」开启并保存，保持「常规 → 交互动画」和 Windows 动画开启。点击程序坞上的单窗口应用，当前窗口向图标收拢，最小化的窗口从图标展开。跨屏、托盘唤起、多窗口选择和无法创建动画的窗口沿用原流程。动画依赖 Windows 缓存的画面，部分应用可能出现短暂空白或边缘阶梯。关闭开关即可恢复系统行为。

QQ 和微信收至托盘后，PrismDock 会尝试通过托盘唤起已有窗口。系统隐藏图标面板可能短暂展开。客户端更新或托盘图标缺失时，可手动从系统托盘打开。

<a id="settings-preview"></a>

### 设置与检查更新

单击托盘图标，打开 **外观与材质**。设置窗口提供浅色实色、深色实色、浅色亚克力、深色亚克力四种外观，点击即可预览。点「保存」保留选择，点「取消」放弃上次保存后的调整。切换页面时如有未保存的修改，可以保存、放弃或留在当前页。滑块长刻度代表默认值，双击滑块可恢复默认值。程序坞主题单独设置，仍可跟随系统。

![Windows 11 上的深色亚克力设置窗口](docs/settings-acrylic.png)

打开 **关于与更新 → 检查更新**，查看 GitHub 最新正式版。仅点击时联网检查，发现新版本后可点击「安装更新」。同意后会下载并校验便携包，在原路径替换程序并重启，沿用原有配置和自启动设置。也可以从发布页手动下载。

### 调整布局与动画

选择显示器和上、下、左、右停靠位置。图标大小可按工作区、DPI 和项目数量自动适配，也能拖动滑块、点击轨道或用方向键微调。双击轨道可恢复该项的默认值。显示参数与固定项可以分别重置。

悬停时图标放大，相邻项目平滑移位。名称标签可换行，尖角跟随指针。可以关闭动画，也可以开启节能模式，将背景采样限制在每秒约 30 次。悬停和进出动画仍按显示器刷新率调度。

<p align="center">
  <img src="docs/label-day.png" width="300" alt="浅色名称标签">
  <img src="docs/label-night.png" width="300" alt="深色名称标签">
</p>

<a id="glass"></a>

## 💧 玻璃材质与截图

PrismDock 通过 DXGI 桌面复制接口采样程序坞下方的背景，用 Direct3D 11 和 HLSL 计算折射、边缘色散和高光。下图来自同一张测试纹理，只改变折射强度。对照两侧圆角附近的格线可以看到位移。

| 折射强度 0 | 折射强度 26 |
| --- | --- |
| ![无折射](docs/control.png) | ![启用折射](docs/glass.png) |

[1.1.0 测试纹理](docs/source.png) · [1.0.0 实机采样区域](docs/live-source.png) · [1.0.0 合成图标前的材质输出](docs/live-glass.png)

- 程序坞可见时，按 **Win + Shift + S** 截图。选区期间背景会暂时冻结，结束后恢复实时折射。程序坞隐藏时不会因截图而弹出。
- 部分第三方工具和直接抓屏的 Print Screen 可能早于程序坞完成切换。此时请先右键开启「截图模式」，30 秒后自动恢复，也可手动结束。分享前请检查冻结画面的内容。
- 为赶在系统取帧前切换，程序坞可见时使用低级键盘钩子识别 Win + Shift + S 和 Print Screen，不拦截输入，不记录或上传按键。
- 捕获被拒绝或显示输出旋转时改用无折射背景。图形初始化失败时使用 GDI 纯色背景。
- 默认运行不保存捕获画面，也不会上传。诊断与验收工具可能在本地写入测试图像。

## 🛠 开发与验证

核心使用 C++20、Win32、Direct3D 11、DirectComposition 和 Windows Shell，无需 WebView 或后台服务。

[构建与打包](docs/BUILD.md) · [技术架构](docs/ARCHITECTURE.md) · [实测结果与已知限制](docs/VALIDATION.md)

## 🙏 致谢

图标使用 [Liquid Composer](https://liquid-composer.vercel.app/) 制作。感谢 LLVM、MinGW-w64 等项目提供工具链。相关授权见[第三方声明](THIRD_PARTY.md)。

## 📄 许可证

PrismDock 源码与自有图标采用 [MIT License](LICENSE)。
