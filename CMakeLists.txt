cmake_minimum_required(VERSION 3.20)
project(NoNoiseTeammate VERSION 1.0.0 LANGUAGES C CXX RC)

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
include_directories(${CMAKE_SOURCE_DIR}/res)   # 图标资源符号 IDI_APP

# ============ 应用图标资源 ============
# 项目路径含中文（不吵队友），CMake 内建 RC 规则会在 build/ 下用含中文的绝对路径调用
# windres，导致 "can't open icon file: Illegal byte sequence"。改为在 res/ 目录内用相对
# 路径手动编译资源对象，彻底规避中文路径；--use-temp-file 规避 popen 调预处理失败。
set(APP_RES_OBJ ${CMAKE_BINARY_DIR}/app_res.o)
add_custom_command(
    OUTPUT ${APP_RES_OBJ}
    # 第一步：在 res/ 内用相对路径编译（规避中文绝对路径 + Illegal byte sequence）
    COMMAND ${CMAKE_RC_COMPILER} --use-temp-file -O coff app.rc -o app_res.o
    # 第二步：拷入 build 树，使链接器可用相对路径引用（规避中文绝对路径）
    COMMAND ${CMAKE_COMMAND} -E copy app_res.o ${APP_RES_OBJ}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/res
    DEPENDS ${CMAKE_SOURCE_DIR}/res/app.rc ${CMAKE_SOURCE_DIR}/res/app.ico
            ${CMAKE_SOURCE_DIR}/res/resource.h
    COMMENT "Compiling application icon resource (app.rc)"
    VERBATIM
)
set_source_files_properties(${APP_RES_OBJ} PROPERTIES
    EXTERNAL_OBJECT TRUE GENERATED TRUE)

add_executable(NoNoiseTeammate WIN32
    src/main.cpp
    src/app.h
    src/audio.h
    src/audio.cpp
    src/window.h
    src/window.cpp
    src/bt_audio.h
    src/bt_audio.cpp
    ${APP_RES_OBJ}      # 应用图标（内嵌到 exe，供资源管理器/任务栏显示）
)

# 完全自包含：背景与图标均在运行时由 GDI+ 生成，无需复制任何外部资源
target_link_libraries(NoNoiseTeammate PRIVATE
    setupapi     # SetupDi API（枚举蓝牙音频设备接口）
    ole32        # COM / WASAPI
    oleaut32
    user32
    gdi32
    gdiplus      # 高清素材加载与抗锯齿绘制
    dwmapi       # DWM 玻璃模糊
    shell32      # 托盘图标
    advapi32     # 注册表持久化
    uuid
    runtimeobject  # WinRT / RoInitialize
)

# 输出到 dist 目录
set_target_properties(NoNoiseTeammate PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    OUTPUT_NAME "NoNoiseTeammate"
)

# ============ 安装/打包：仅复制单 exe ============
install(TARGETS NoNoiseTeammate RUNTIME DESTINATION bin)
