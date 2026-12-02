cmake_minimum_required(VERSION 3.20)
project(NoNoiseTeammate VERSION 2.0.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/Zc:__cplusplus /utf-8 $<$<CONFIG:Release>:/O2>)
    add_link_options(/SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup)
else()
    add_compile_options(-Os -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -Wall -Wextra)
    add_link_options(-static -static-libgcc -static-libstdc++ -s
        -Wl,--gc-sections -Wl,--as-needed -Wl,--exclude-all-symbols
        -Wl,--subsystem,windows -mwindows)
endif()

add_compile_definitions(UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00
)

include_directories(${CMAKE_SOURCE_DIR}/src)
include_directories(${CMAKE_SOURCE_DIR}/res)

if(MINGW)
    # MinGW windres 在含中文的绝对路径下容易编码出错，故在 res/ 内输出临时文件后移动到 build 目录
    set(APP_RES_OBJ "${CMAKE_BINARY_DIR}/app_res.o")
    add_custom_command(
        OUTPUT "${APP_RES_OBJ}"
        COMMAND ${CMAKE_RC_COMPILER} --use-temp-file -O coff app.rc -o app_res.o
        COMMAND ${CMAKE_COMMAND} -E copy app_res.o "${APP_RES_OBJ}"
        COMMAND ${CMAKE_COMMAND} -E remove -f app_res.o
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/res"
        DEPENDS "${CMAKE_SOURCE_DIR}/res/app.rc" "${CMAKE_SOURCE_DIR}/res/app.ico"
                "${CMAKE_SOURCE_DIR}/res/resource.h"
        COMMENT "Compiling application icon resource (app.rc)"
        VERBATIM
    )
    set_source_files_properties("${APP_RES_OBJ}" PROPERTIES
        EXTERNAL_OBJECT TRUE GENERATED TRUE)
else()
    set(APP_RES_OBJ "${CMAKE_SOURCE_DIR}/res/app.rc")
endif()

add_executable(NoNoiseTeammate WIN32
    src/main.cpp
    src/app.h
    src/audio.h
    src/audio.cpp
    src/window.h
    src/window.cpp
    src/bt_audio.h
    src/bt_audio.cpp
    ${APP_RES_OBJ}
)

target_link_libraries(NoNoiseTeammate PRIVATE
    setupapi
    bthprops
    ole32
    oleaut32
    propsys
    user32
    gdi32
    gdiplus
    dwmapi
    shell32
    advapi32
    shcore
    uuid
    runtimeobject
)

set_target_properties(NoNoiseTeammate PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
    OUTPUT_NAME "NoNoiseTeammate"
)

install(TARGETS NoNoiseTeammate RUNTIME DESTINATION bin)
