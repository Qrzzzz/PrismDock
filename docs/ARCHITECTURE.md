# 技术架构

## 窗口与桌面

`app/main.cpp` 持有应用模型、消息窗口、通知区域图标、会话互斥量和每个输出上的 Dock 实例。窗口为 TOOLWINDOW、NOACTIVATE、TOPMOST 弹窗，直接使用 rcWork 定位。没有 AppBar 注册、隐藏任务栏、修改工作区、注入进程或安装服务。注册 TaskbarCreated 消息用于 Explorer 恢复后重建入口。启动时读取 [WTS 会话锁定状态](https://learn.microsoft.com/en-us/windows/win32/api/wtsapi32/ns-wtsapi32-wtsinfoex_level1_w)，随后通过会话通知处理锁定和解锁。锁屏启动时暂不创建程序坞表面。

`windowing/watch.h` 通过进程外 [SetWinEventHook](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwineventhook) 监听前台、移动、显示、隐藏、最小化、cloaking 和桌面变化。事件回调仅筛选并投递消息，相关事件合并后在 UI 线程重算。仅桌面模式检查 Shell 窗口、Progman 和 Explorer 的 WorkerW。对焦点暂空、任务栏或最小化过渡额外检查普通任务窗口。切换结束后延迟复核可见性及 Z 序。自有交互窗口继承最近桌面状态。智能模式排除自身、任务栏、最小化、DWM 隐匿及 [不在当前虚拟桌面的窗口](https://learn.microsoft.com/windows/win32/api/shobjidl_core/nf-shobjidl_core-ivirtualdesktopmanager-iswindowoncurrentvirtualdesktop)，使用 DWM 扩展边界判断相交。完全透明的分层窗口不计为遮挡。

只有智能隐藏启用了触边唤出，且至少有一个程序坞隐藏或已被触边唤出时，才启用 [WH_MOUSE_LL](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelmouseproc)。独立消息线程记录最新鼠标位置，最多挂起一条移动通知，继续传递输入。UI 线程判断触发带、离开宽限时间和预览区域。触边唤出时跳过遮挡枚举，前台全屏与任务切换仍优先隐藏。

每个实例根据 MONITORINFO、有效 DPI 和刷新率计算物理像素位置。布局沿主轴计算，左右侧交换坐标。显示、DPI、主题和系统设置变化触发重建。动画按经过时间求解阻尼弹簧。图标放大与相邻位移共用当前帧的缩放量，换位、底板宽度和窗口进出各自保留速度。遵循 Windows 客户区动画开关。空闲时消息循环阻塞等待，停止定时绘帧。

## 设置与更新

`settings/panel.cpp` 负责设置分页、布局、焦点与 DPI，`settings/paint.cpp` 绘制控件状态。主设置窗口与程序坞共用消息循环，原生按钮、下拉框和滑块保留键盘操作。设置和直接拖放、排序等操作先写入临时文件，替换配置成功后再提交内存状态。读取时批量取得固定项和排除项的字符串，兼容旧配置的引号与启动参数。仅修改设置窗口外观时保留程序坞的图形设备。

`windowing/surface.cpp` 为设置和按需打开的缩略图窗口提供圆角绘制与配色。Windows 11 22H2 起通过 [DWM 系统背景](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type) 请求 Desktop Acrylic。系统不支持、关闭透明效果或启用高对比度时使用实色。Windows 也会根据焦点和电源策略调整[亚克力呈现](https://learn.microsoft.com/en-us/windows/apps/design/style/acrylic)。设置和程序坞的材质独立，设置无需额外的 D3D 设备和桌面捕获。客户区按条带绘制，限制 UxTheme 缓冲区的大小。圆角使用预乘透明度，文字用 [DTT_COMPOSITED](https://learn.microsoft.com/en-us/windows/win32/api/uxtheme/ns-uxtheme-dttopts) 合成。

`settings/update.cpp` 只在用户点击检查时，通过后台线程和 WinHTTP 向 [GitHub 最新正式版入口](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases) 发出 HTTPS HEAD 请求。关闭自动重定向，仅接受本仓库形如 `v1.2.3` 的正式标签，按三段数字比较。网络异常时允许重试。「安装更新」在用户确认后启动系统 Windows PowerShell，从同一个正式标签下载 x64 ZIP 和 SHA256SUMS.txt。校验 ZIP 的 SHA-256、唯一目标条目和 EXE 版本后，通过控制窗口核对进程并请求退出。存在未保存修改、鼠标捕获或其他对话框时拒绝更新。原目录替换后等待新版消息循环响应，启动失败时尝试恢复旧程序。若无法安全退出新进程，则保留备份位置并提示用户。配置和自启动指向的路径不需要迁移。

## 真实纹理与材质

1. 通过 HMONITOR 匹配 DXGI 输出及对应适配器。D3D11 创建 BGRA 设备，交换链的预乘 Alpha 图像提交至 DirectComposition。WIC 将 HICON 转为预乘 BGRA，D3D11 缓存纹理并绘制图标和状态点。
2. 启动捕获前要求 [WDA_EXCLUDEFROMCAPTURE](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwindowdisplayaffinity) 设置成功。该属性依赖 DWM 和捕获路径，不能单靠 API 成功判定排除有效。使用 LiveTest 复核输出。
3. 可见时由工作线程阻塞等待 [DXGI Desktop Duplication](https://learn.microsoft.com/windows/win32/direct3ddxgi/desktop-dup-api)。跳过包括首次获取在内的[纯指针帧](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/ns-dxgi1_2-dxgi_outdupl_frame_info)。第一张实际桌面帧初始化整个程序坞表面。后续仅把与玻璃和磨砂采样范围相交的脏矩形、移动目标对应的行复制到 staging 纹理，按原始行字节计算 64 位指纹。仅保留行指纹和 GPU 纹理，避免常驻另一份 CPU 图像。指纹存在理论碰撞可能。FP16 输出根据 SDR 白电平转换，合并两次绘制之间的更新区域。节能模式将背景采样节奏限制在约 30 Hz，交互动画仍按显示器刷新率调度。捕获与渲染[共享 D3D11 设备](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-render-multi-thread-intro)，启用 ID3D11Multithread 保护，更新和读取背景纹理时互斥。UI 线程只将最新一份绘制参数和带图标引用的精灵列表交给呈现线程，后者按顺序绘制和调用 Present。若上一帧尚未完成，新参数覆盖未取走的旧参数。先提交唤出画面，再通知采集线程建立复制会话。旧会话在采集线程内部收尾，呈现线程无需等待。截图模式暂停复制并临时解除捕获排除。

系统截图工具可能在窗口获得焦点之前完成取帧。Dock 可见时安装 WH_KEYBOARD_LL，识别 Win + Shift + S 和 Print Screen 后只投递消息，继续传递键盘事件。UI 线程先暂停复制，再解除显示排除。选区不参与普通全屏与遮挡判定，隐藏的 Dock 保持隐藏。退出选区后按当前前台重新判定可见性，恢复采样前等待旧复制线程退出。快捷键没有打开选区时在 1.5 秒后复核。手动截图模式仍独立计时。
4. `shaders/glass.hlsl` 从圆角矩形的有符号距离估算法线，以边缘距离衰减折射偏移，按通道改变采样位置产生色散。螺旋采样控制磨砂，鼠标方向影响高光，距离控制内阴影、轮廓抗锯齿和外部阴影。实际启用需收到桌面帧。
5. 开始隐藏时停止捕获，退出动画复用最后纹理。完全隐藏后停止绘制。智能隐藏并允许触边时，启动阶段在后台预建图形设备、交换链和纹理，首次显示才绑定窗口，隐藏后保留设备与图标缓存以减少再次唤出时的初始化。其他模式在完全隐藏 15 秒后释放设备。锁屏或显示配置重建会销毁表面。[桌面复制接口失效](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgioutputduplication-acquirenextframe)时清除旧帧、保留交换链和图标纹理，重新建立捕获。设备丢失时重建渲染器。捕获被拒绝时仅在可见期间隔五秒重试。旋转输出暂走降级路径。WS_EX_NOREDIRECTIONBITMAP 合成失败时改用 GDI。

## 应用和持久化

`shell/integration.cpp` 异步从 Shell 解析 PIDL、EXE、LNK、应用标识和图标。应用选择器先展示已固定项，后台枚举 AppsFolder 和 Steam，按目标和参数去重，保留加载期间的勾选变动，再按可见范围批量提取图标。`shell/icon_batch.cpp` 在需要解析 AppsFolder 时用同一个 EXE 启动短时工作进程，通过私有共享内存和事件传回结果。调用方在请求下一项前复制图标，批次完成即通知子进程退出。无法启动时在后台线程内直接调用 Shell。此路径不安装服务或在磁盘上创建图标缓存。首次显示等待图标或 400 毫秒，以先到者为准。

评估 100 MB 目标时采用进程总工作集，以十进制 MB 计，私有提交单独列出。启动和应用选择器加载期间还要计入短时工作进程。程序不调用清空工作集的接口。实际结果见[验收记录](VALIDATION.md)。

通过 AUMID、目标可执行路径或特定系统应用规则匹配顶层窗口。DWM 缩略图仅在选择器打开时注册，关闭时注销。预览按可用工作区和停靠边计算行列，放不下时按行滚动，键盘选中项保持可见。切换与关闭前复核目标窗口和所属线程。固定列表和会话最近列表分别维护。最近记录最多 24 项，按工作区实际能容纳的数量显示前 0 至 8 项。使用前台事件排序和可见应用补位，文件夹路径通过 IShellWindows 获取。关闭后可保留会话记录，退出时清除。仅在识别到 QQ 或微信的相应窗口类型、标题、大小和进程时才把隐藏窗口纳入激活候选。

拖放通过 OLE IDropTarget 读取 CF_HDROP。按未放大的主轴坐标计算插入槽并用弹簧动画打开空间，避免让位后命中目标来回跳动。取消固定只改变列表。回收操作使用带确认的 IFileOperation，释放数据后向源返回 DROPEFFECT_NONE，避免源进程再删除。回收站变化通过 Shell 通知触发查询。配置使用同目录 UTF-16 INI，完整写入临时文件后替换。首次运行创建配置后，默认登记当前用户 Run 项，并提示用户选择是否保留。已有配置沿用原选择。
