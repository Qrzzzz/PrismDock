# 技术架构

## 窗口与桌面

`app/main.cpp` 持有应用模型、消息窗口、通知区域图标、会话互斥量和每个输出上的 Dock 实例。窗口为 TOOLWINDOW、NOACTIVATE、TOPMOST 弹窗，直接使用 rcWork 定位。没有 AppBar 注册、隐藏任务栏、修改工作区、注入进程或安装服务。注册 TaskbarCreated 消息用于 Explorer 恢复后重建入口。

`windowing/watch.h` 通过进程外 [SetWinEventHook](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwineventhook) 监听前台、移动、显示、隐藏、最小化、cloaking 和桌面变化。事件回调仅筛选并投递消息，相关事件合并后在 UI 线程重算。仅桌面模式检查 Shell 窗口、Progman 和 Explorer 的 WorkerW。对焦点暂空、任务栏或最小化过渡额外检查普通任务窗口。切换结束后延迟复核可见性及 Z 序。自有交互窗口继承最近桌面状态。智能模式排除自身、任务栏、最小化、DWM 隐匿及 [不在当前虚拟桌面的窗口](https://learn.microsoft.com/windows/win32/api/shobjidl_core/nf-shobjidl_core-ivirtualdesktopmanager-iswindowoncurrentvirtualdesktop)，使用 DWM 扩展边界判断相交。完全透明的分层窗口不计为遮挡。智能模式开启触边选项且处于隐藏或边缘唤出状态时，通过 WH_MOUSE_LL 获取移动事件的屏幕坐标。回调在本程序的消息线程上执行，不读取按键，不拦截输入。仅桌面模式不安装该钩子。

每个实例根据 MONITORINFO、有效 DPI 和刷新率计算物理像素位置。布局沿主轴计算，左右侧交换坐标。显示、DPI、主题和系统设置变化触发重建。动画使用经过时间、临界阻尼响应和高精度等待定时器。空闲时消息循环阻塞等待，停止定时绘帧。

## 真实纹理与材质

1. 通过 HMONITOR 匹配 DXGI 输出及对应适配器。D3D11 创建 BGRA 设备，交换链的预乘 Alpha 图像提交至 DirectComposition。WIC 将 HICON 转为预乘 BGRA，D3D11 缓存纹理并绘制图标和状态点。
2. 启动捕获前要求 [WDA_EXCLUDEFROMCAPTURE](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwindowdisplayaffinity) 设置成功。该属性依赖 DWM 和捕获路径，不能单靠 API 成功判定排除有效。使用 LiveTest 复核输出。
3. 可见时由工作线程阻塞等待 [DXGI Desktop Duplication](https://learn.microsoft.com/windows/win32/direct3ddxgi/desktop-dup-api)。过滤指针帧及无关脏矩形、移动目标。仅将与程序坞相交的画面区域复制到 staging 纹理，按原始行字节计算 64 位指纹。仅保留行指纹和 GPU 纹理，避免常驻另一份 CPU 图像。指纹存在理论碰撞可能。FP16 输出在裁剪后根据 SDR 白电平转换。捕获与渲染共享 D3D11 设备，启用 ID3D11Multithread 保护，更新纹理和提交绘制时互斥。截图模式暂停复制并临时解除捕获排除。
4. `shaders/glass.hlsl` 从圆角矩形的有符号距离估算法线，以边缘距离衰减折射偏移，按通道改变采样位置产生色散。螺旋采样控制磨砂，鼠标方向影响高光，距离控制内阴影、轮廓抗锯齿和外部阴影。实际启用需收到桌面帧。
5. 开始隐藏时停止捕获，退出动画复用最后纹理。完全隐藏后停止绘制，延迟释放图形设备。捕获或设备丢失后重建，拒绝访问时可见期间隔五秒重试。旋转输出暂走降级路径。WS_EX_NOREDIRECTIONBITMAP 合成失败时改用 GDI。

## 应用和持久化

`shell/integration.cpp` 异步从 Shell 解析 PIDL、EXE、LNK、应用标识和图标。设置中的应用选择器枚举 AppsFolder。通过 AUMID、目标可执行路径或特定系统应用规则匹配顶层窗口。DWM 缩略图仅在选择器打开时注册，关闭时注销。固定列表和会话最近列表分别维护。最近记录最多 24 项，显示前 0 至 8 项。使用前台事件排序和可见应用补位，文件夹路径通过 IShellWindows 获取。关闭后可保留会话记录，退出时清除。仅在识别到 QQ 或微信的相应窗口类型、标题、大小和进程时才把隐藏窗口纳入激活候选。

拖放通过 OLE IDropTarget 读取 CF_HDROP。按未放大的主轴坐标计算插入槽并用弹簧动画打开空间，避免让位后命中目标来回跳动。取消固定只改变列表。回收操作使用带确认的 IFileOperation，释放数据后向源返回 DROPEFFECT_NONE，避免源进程再删除。回收站变化通过 Shell 通知触发查询。配置使用同目录 UTF-16 INI，完整写入临时文件后替换。开机启动仅在设置变更时写入当前用户 Run 项。
