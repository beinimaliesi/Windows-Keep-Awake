cmake_minimum_required(VERSION 3.21)

project(KeepAwake VERSION 1.0.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 静态链接 MSVC 运行时，产物为可独立分发的单文件 exe
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(APP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/app.ico")
set(APP_MANIFEST_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/app.manifest")
set(RESOURCE_HEADER_PATH "${CMAKE_CURRENT_SOURCE_DIR}/src/resource.h")

# VERSIONINFO 的 FILEVERSION 固定为四段数字；project() 只给出三段时补 0。
if(PROJECT_VERSION_TWEAK STREQUAL "")
    set(PROJECT_VERSION_TWEAK 0)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/app.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
    @ONLY
)

add_executable(KeepAwake WIN32
    src/main.cpp
    src/main_window.cpp
    src/keep_awake.cpp
    src/auto_start.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
)

set_property(
    SOURCE "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
    PROPERTY OBJECT_DEPENDS "${APP_ICON_PATH};${APP_MANIFEST_PATH};${RESOURCE_HEADER_PATH}"
)

target_compile_definitions(KeepAwake PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00
)

target_compile_options(KeepAwake PRIVATE
    /W4
    /permissive-
    /utf-8
)

# 清单已由 app.rc 以 RT_MANIFEST 资源嵌入，关闭链接器自动生成的清单。
target_link_options(KeepAwake PRIVATE /MANIFEST:NO)

target_link_libraries(KeepAwake PRIVATE
    user32
    gdi32
    gdiplus
    comctl32
    advapi32
)

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT KeepAwake)
