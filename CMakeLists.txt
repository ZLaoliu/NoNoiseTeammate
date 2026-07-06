cmake_minimum_required(VERSION 3.20)
project(NoNoiseTeammate VERSION 1.0.0 LANGUAGES C CXX)

# ============ 全局构建选项 ============
# 目标：单文件 exe，无运行时依赖，体量小，内存占用低
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 静态链接运行时（避免需要 MSVCRT/UCRT DLL 依赖）
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/MT /O1 /Zc:__cpluplus /utf-8)
    add_link_options(/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /NODEFAULTLIB:MSVCRT.lib)
else()
    # MinGW GCC
    add_compile_options(-Os -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti)
    add_link_options(-static -static-libgcc -static-libstdc++ -s
        -Wl,--gc-sections -Wl,--exclude-all-symbols
        -Wl,--subsystem,windows -mwindows)
endif()

# Unicode 支持
add_compile_definitions(UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00  # Windows 10+
)

include_directories(${CMAKE_SOURCE_DIR}/src)

add_executable(NoNoiseTeammate WIN32
    src/main.cpp
    src/app.h
    src/app.cpp
    src/bluetooth.h
    src/bluetooth.cpp
    src/audio.h
    src/audio.cpp
    src/window.h
    src/window.cpp
    src/bt_audio.h
    src/bt_audio.cpp
)

target_link_libraries(NoNoiseTeammate PRIVATE
    bthprops    # 蓝牙 API
    bluetoothapis
    setupapi    # SetupDi API
    ole32       # COM / WASAPI
    oleaut32
    avrt        # 多媒体
    winmm
    user32
    gdi32
    comctl32
    comdlg32
    shell32
    advapi32
    uuid
    ksuser
    runtimeobject  # WinRT / RoInitialize
)

# 输出到 dist 目录
set_target_properties(NoNoiseTeammate PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    OUTPUT_NAME "NoNoiseTeammate"
)

# ============ 安装/打包：仅复制单 exe ============
install(TARGETS NoNoiseTeammate RUNTIME DESTINATION bin)
