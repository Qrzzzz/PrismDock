# 构建和打包

使用 64 位 Windows、CMake 3.23 以上、Ninja 和支持 C++20 的 LLVM-MinGW。本地构建使用 CMake 4.4.0、Ninja 1.13.2 和 [LLVM-MinGW 20261215 UCRT x86_64](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215)。编译器归档 SHA-256 为 `3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797`。将解压后的 bin、CMake 和 Ninja 放入 PATH。推荐 PowerShell 7。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DLOCAL_GPU_TEST=ON
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
./tests/smoke.ps1 -Exe ./build/PrismDock.exe -Seconds 10
./build/LiveTest.exe --optics
./build/LiveTest.exe
./build/FlowTest.exe --pointer
./tests/idle.ps1 -Exe ./build/PrismDock.exe -Grid -Seconds 30
./app/package.ps1 -Build build
```

运行桌面测试前先退出其他 PrismDock 实例。`--optics` 单独运行真实桌面网格检查。LiveTest 和带 --pointer 的 FlowTest 会操作当前桌面，先阅读验收说明。交互测试在独立的临时目录内运行，保留测试结果。测试程序详细说明见 [验收记录](VALIDATION.md)。默认关闭 LOCAL_GPU_TEST 时，CTest 仅运行不需要桌面的状态策略测试。真实桌面验证程序必须单独运行。

CMake 会将项目版本同时写入 EXE 版本资源和设置窗口。设置使用系统 Win32 控件、DWM、UxTheme 和 WinHTTP，无需额外运行时。编译和默认 CTest 不依赖 GitHub 更新服务。

构建时 CompileGlass 调用系统 D3DCompiler，将 HLSL 编译为字节码并嵌入程序。修改着色器后重新构建。图标由 Liquid Composer 制作。用编辑器打开 app/PrismDock.icon.zip，导出 1024 像素 PNG 到 app/PrismDock.png，然后在安装 Pillow 的 Python 3 环境中运行 python app/icon.py。仓库已包含多尺寸 ICO，日常编译不需要 Python。

打包脚本输出主程序 ZIP、独立测试 ZIP 和 SHA256SUMS.txt，按清单取文件，回解主包复核哈希。工作流在 main、PR 和手动触发时编译、执行无桌面测试并上传构件。推送 v 开头的版本标签会创建 GitHub Release。带连字符的标签发布为预览版。正式版需同步更新 CMake 项目版本和 docs/releases 下的同名发布说明。

CMake 保留 MSVC 配置分支，未在本机使用 Visual Studio 工具链验证。
