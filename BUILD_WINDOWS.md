# Windows 编译指南

本项目是终端 TUI 程序，Windows 下推荐使用 **MSYS2 + MinGW-w64（UCRT64）** 工具链。
当前源码使用了 GCC 的 `<bits/stdc++.h>` 和 `uint` 类型，MSVC 无法直接编译；如需使用 Visual Studio，请先参考文末的 [MSVC 说明](#8-msvc可选)。

## 1. 环境要求

- Windows 10/11（64 位）
- [MSYS2](https://www.msys2.org/)
- CMake >= 3.18（推荐使用最新版）
- Ninja
- Git（CMake 的 FetchContent 需要用它拉取依赖）
- 可访问 Gitee、GitCode、清华镜像和 ghproxy.net

> 建议把项目放在纯英文、无空格的路径下，例如 `C:\Projects\xterfusion_player`。部分第三方库对中文路径支持不佳。

## 2. 安装 MSYS2 和工具链

1. 下载并安装 MSYS2：
   - 官网：<https://www.msys2.org/>
   - 清华镜像：<https://mirrors.tuna.tsinghua.edu.cn/msys2/distrib/msys2-x86_64-latest.exe>

2. 打开 **MSYS2 UCRT64** 终端（不是 MSYS2 MSYS），先更新软件包：

   ```bash
   pacman -Syu
   ```

   如果提示关闭终端，关闭后重新打开 UCRT64 终端，再执行一次 `pacman -Syu`。

3. 安装编译工具和依赖：

   ```bash
   pacman -S --needed base-devel \
       mingw-w64-ucrt-x86_64-toolchain \
       mingw-w64-ucrt-x86_64-cmake \
       mingw-w64-ucrt-x86_64-ninja \
       git
   ```

4. 确认工具链：

   ```bash
   g++ --version
   cmake --version
   ninja --version
   git --version
   ```

   `g++` 应来自 `/ucrt64/bin`。

## 3. 获取源码

在 MSYS2 UCRT64 终端中：

```bash
cd /c/Projects
git clone <仓库地址> xterfusion_player
cd xterfusion_player
```

## 4. 配置与编译

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

说明：

- 首次配置会自动下载 ftxui、miniaudio、cava、lyra、taglib、fftw3，需要联网。
- FFTW 会编译大量 codelet，Windows 上首次编译可能需要几分钟，请耐心等待。
- 生成的程序位于 `build/xtp.exe`。
- CMakeLists 默认给 MinGW 加了 `-static`，生成的 exe 不依赖 `libstdc++-6.dll`、`libgcc_s_seh-1.dll`、`libwinpthread-1.dll`。如需关闭：

  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DXTP_MINGW_STATIC=OFF
  ```

## 5. 运行

在 MSYS2 终端中：

```bash
./build/xtp.exe --help
./build/xtp.exe "D:/Music"
```

在 PowerShell 中：

```powershell
.\build\xtp.exe --help
.\build\xtp.exe "D:\Music"
```

如果中文显示乱码，建议使用 **Windows Terminal**，并在 PowerShell 中执行：

```powershell
chcp 65001
```

## 6. 依赖镜像

CMakeLists.txt 中已经配置了国内镜像：

| 依赖 | 地址 |
| --- | --- |
| ftxui | `https://gitee.com/mirrors/ftxui.git` |
| miniaudio | `https://gitee.com/mirrors/miniaudio.git` |
| cava | `https://gitcode.com/gh_mirrors/ca/cava.git` |
| lyra | `https://ghproxy.net/https://github.com/bfgroup/Lyra.git` |
| taglib | `ghproxy.net` 加速地址优先，GitHub / taglib.org 回退 |
| fftw3 | 清华镜像优先，Debian 官方镜像回退 |

如果配置阶段下载失败，可以：

1. 删除对应的下载目录后重试：

   ```bash
   rm -rf build/_deps/<name>-src build/_deps/<name>-subbuild
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   ```

   其中 `<name>` 为 `ftxui`、`miniaudio`、`cava`、`lyra`、`taglib` 或 `fftw3`。

2. 使用本地已有的源码目录（离线构建）：

   ```bash
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
       -DFETCHCONTENT_SOURCE_DIR_FTXUI=C:/deps/ftxui \
       -DFETCHCONTENT_SOURCE_DIR_MINIAUDIO=C:/deps/miniaudio \
       -DFETCHCONTENT_SOURCE_DIR_CAVA=C:/deps/cava \
       -DFETCHCONTENT_SOURCE_DIR_LYRA=C:/deps/Lyra \
       -DFETCHCONTENT_SOURCE_DIR_TAGLIB=C:/deps/taglib-2.3.2 \
       -DFETCHCONTENT_SOURCE_DIR_FFTW3=C:/deps/fftw3-3.3.11
   ```

   > `taglib` 的源码目录必须是官方 release 包（内含 `3rdparty/utfcpp`），直接 clone 的源码仓库缺少该子模块。

## 7. 常见问题

### `git` 找不到或 FetchContent 下载失败

确认 Git 已安装，并且当前终端能执行 `git --version`。安装或修改 PATH 后需要重新打开终端。

### CMake 配置阶段卡在下载依赖

先确认网络能访问上表中的镜像。`taglib` 和 `lyra` 使用 `ghproxy.net` 加速；如果加速地址不可用，可以临时把 CMakeLists.txt 中对应地址换回官方 GitHub 地址。`taglib` 已经内置了 GitHub 官方地址作为回退。

### 链接时报 `AudioPlayer` 未定义

说明 `src/audio/audio_player.cpp` 尚未恢复或尚未实现。当前仓库正处于音频模块重构阶段，需要先补全该文件。

### 缺少 `libstdc++-6.dll` 等 DLL

默认已经静态链接 MinGW 运行库。如果使用了 `-DXTP_MINGW_STATIC=OFF`，可以：

- 把 `C:\msys64\ucrt64\bin` 加入 `PATH`，或
- 把缺少的 DLL 复制到 `xtp.exe` 同目录。

### 切换编译器后编译报错

MSVC 和 MinGW 的构建目录不能混用。切换工具链时请删除旧的 `build` 目录重新配置。

### CMake 报 FFTW 的 `cmake_minimum_required` 策略错误

请升级到 CMake 3.18 以上；CMakeLists.txt 已针对 FFTW 3.3.11 的旧策略做了兼容处理。

## 8. MSVC（可选）

当前源码不能直接被 MSVC 编译，使用前至少需要做以下修改：

- 把 `src/main.cpp` 中的 `#include <bits/stdc++.h>` 替换为标准头文件；
- 把 `MusicFile::length` 使用的非标准 `uint` 改为 `unsigned int` 或 `std::uint32_t`；
- 含中文的文件名/路径建议使用 UTF-8 系统区域设置，或先使用纯英文路径测试。

完成源码适配后，可以用 Visual Studio 2022 构建：

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
```

生成位置：`build-msvc\Release\xtp.exe`。

CMakeLists.txt 已为 MSVC 添加 `/utf-8`，并定义了 `NOMINMAX`、`WIN32_LEAN_AND_MEAN`，避免 Windows 头文件宏冲突。
