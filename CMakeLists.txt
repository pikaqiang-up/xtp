cmake_minimum_required(VERSION 3.10.0)

project(xterfusion_player)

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
    kissfft
    GIT_REPOSITORY https://github.com/mborgerding/kissfft.git
    GIT_TAG 131.2.0
)
FetchContent_MakeAvailable(ftxui miniaudio kissfft)

aux_source_directory (src/ SRC_DIR)
add_executable(xtp ${SRC_DIR})

target_link_libraries(xtp
    PRIVATE
        ftxui::screen
        ftxui::dom
        ftxui::component
        miniaudio
        kissfft::kissfft
)
