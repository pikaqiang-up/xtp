cmake_minimum_required(VERSION 3.18)

project(xterfusion_player)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 统一使用 C++17（main.cpp 使用 std::filesystem，FTXUI/TagLib 也要求 17）
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# URL 下载的依赖使用解压时间戳（CMake >= 3.24）
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

include(FetchContent)
FetchContent_Declare(
    ftxui
    GIT_REPOSITORY https://gitee.com/mirrors/ftxui.git
    GIT_TAG v7.0.3
)
FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://gitee.com/mirrors/miniaudio.git
    GIT_TAG 0.11.26
)
FetchContent_Declare(
    lyra
    # GitHub 加速镜像；官方地址 https://github.com/bfgroup/Lyra.git
    GIT_REPOSITORY https://ghproxy.net/https://github.com/bfgroup/Lyra.git
    GIT_TAG 1.8.0
)
FetchContent_Declare(
    taglib
    # 官方发布包，已包含 utfcpp 子模块；源码仓库直接 clone 会缺 3rdparty/utfcpp
    # 优先走国内 GitHub 加速镜像，官方地址作为回退
    URL https://ghproxy.net/https://github.com/taglib/taglib/releases/download/v2.3.2/taglib-2.3.2.tar.gz
        https://github.com/taglib/taglib/releases/download/v2.3.2/taglib-2.3.2.tar.gz
        https://taglib.org/releases/taglib-2.3.2.tar.gz
    URL_HASH SHA256=3ca2d8afaa7f1cf7f6ed10e511ebc368bfacd6dcaa3dbfa690b89e502e8963dc
)
FetchContent_Declare(
    fftw3
    # 官方发布包（含预生成的 codelets）；GitHub 源码树缺少这些文件，无法直接链接
    URL https://mirrors.tuna.tsinghua.edu.cn/debian/pool/main/f/fftw3/fftw3_3.3.11.orig.tar.gz
        https://deb.debian.org/debian/pool/main/f/fftw3/fftw3_3.3.11.orig.tar.gz
    URL_HASH SHA256=5630c24cdeb33b131612f7eb4b1a9934234754f9f388ff8617458d0be6f239a1
)
FetchContent_Declare(
    cava
    # GitCode 上的 GitHub 镜像；官方地址 https://github.com/karlstav/cava.git
    GIT_REPOSITORY https://gitcode.com/gh_mirrors/ca/cava.git
    GIT_TAG 1.0.0
    # 只下载源码；cava 自带 CMake 在 Windows 下会构建完整的 cava 程序并依赖 SDL/GLEW
    SOURCE_SUBDIR cmake/xtp-no-cava-cmake
)
FetchContent_MakeAvailable(ftxui miniaudio lyra)

# FFTW 3.3.11 的 CMakeLists 仍声明 cmake_minimum_required(3.0)，CMake 4.x 需要放宽策略版本。
# 固定构建静态库并关闭测试，保证 Linux(gcc) 与 Windows(mingw) 行为一致。
set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTS OFF)
FetchContent_MakeAvailable(fftw3)
unset(CMAKE_POLICY_DEFAULT_CMP0077)
unset(CMAKE_POLICY_VERSION_MINIMUM)
unset(BUILD_SHARED_LIBS)
unset(BUILD_TESTS)

FetchContent_MakeAvailable(cava)

# 在本地统一编译 cavacore，避免依赖 cava 自带 CMake 的平台差异
add_library(cavacore STATIC ${cava_SOURCE_DIR}/cavacore.c)
target_include_directories(cavacore PUBLIC ${cava_SOURCE_DIR} ${fftw3_SOURCE_DIR}/api)
target_link_libraries(cavacore PUBLIC fftw3)
if(UNIX)
    target_link_libraries(cavacore PUBLIC m)
endif()

# TagLib：静态构建，关闭测试、示例和 C bindings
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
set(BUILD_EXAMPLES OFF)
set(BUILD_BINDINGS OFF)
FetchContent_MakeAvailable(taglib)
unset(BUILD_SHARED_LIBS)
unset(BUILD_TESTING)
unset(BUILD_EXAMPLES)
unset(BUILD_BINDINGS)

# TagLib 构建树的 target 未导出头文件路径，这里补全源码目录
get_property(TAGLIB_INCLUDE_DIRS DIRECTORY "${taglib_SOURCE_DIR}/taglib" PROPERTY INCLUDE_DIRECTORIES)
list(APPEND TAGLIB_INCLUDE_DIRS "${taglib_SOURCE_DIR}" "${taglib_SOURCE_DIR}/taglib")

aux_source_directory (src/ SRC_DIR)
file(GLOB_RECURSE SRC_DIR CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cxx"
)
add_executable(xtp ${SRC_DIR})

# Windows 平台适配
if(WIN32)
    # 避免 windows.h 的 min/max 宏和冗余定义干扰 C++ 标准库
    target_compile_definitions(xtp PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
endif()

# 源码中包含中文字符串，MSVC 需要显式按 UTF-8 解析
if(MSVC)
    target_compile_options(xtp PRIVATE /utf-8)
endif()

# MinGW 默认静态链接运行库，生成不依赖 libstdc++/libgcc/winpthread DLL 的 exe
option(XTP_MINGW_STATIC "MinGW 下静态链接运行库（-static）" ON)
if(MINGW AND XTP_MINGW_STATIC)
    target_link_options(xtp PRIVATE -static)
endif()

target_include_directories(xtp PRIVATE ${TAGLIB_INCLUDE_DIRS})

target_link_libraries(xtp
    PRIVATE
        ftxui::screen
        ftxui::dom
        ftxui::component
        miniaudio
        bfg::lyra
        cavacore
        tag
)
