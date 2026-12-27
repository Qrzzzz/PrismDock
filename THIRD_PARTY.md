# 第三方声明

项目自有源代码及程序图标按 MIT 授权。没有复制参考项目的源码、着色器、图标或其他资产。未引入 LiquiDock、Electron、WebView 或第三方运行服务。

设置界面使用 [Lucide](https://lucide.dev/) 图标（lucide-static 1.96.0 字体子集，由 fontTools 提取并重命名为 PrismLucide）。许可见 [licenses/Lucide.txt](licenses/Lucide.txt)。

本地 x64 包由 LLVM-MinGW 20261215 UCRT x86_64 编译，静态链接 C++ 运行库和 MinGW 启动代码。随包提供该工具链中的原始许可文件。

* LLVM、libc++ 和相关运行库适用 [Apache 2.0 with LLVM Exceptions](licenses/LLVM.txt)。
* [MinGW-w64 运行时](licenses/COPYING.MinGW-w64-runtime.txt) 包含多项版权及许可，按其二进制分发说明保留全文。
* [winpthreads](licenses/COPYING.winpthreads.txt) 的声明一并保留。

系统 DLL、UCRT、D3DCompiler_47、图形驱动、系统字体由 Windows 提供。应用图标从本机 Shell 提取，不打包分发。CMake、Ninja、Python、GitHub Actions 仅供构建或测试。使用不同工具链发布时，重新检查其运行库分发条件。
