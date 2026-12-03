cmake_minimum_required(VERSION 3.20)
project(GrassLauncher VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(GrassLauncher WIN32
    src/main.cpp
    src/util.cpp
    src/http.cpp
    src/zip.cpp
    src/java.cpp
    src/launcher.cpp
    src/mods.cpp
    src/server.cpp
    vendor/miniz/miniz.c
)

target_include_directories(GrassLauncher PRIVATE
    vendor
    vendor/miniz
)

target_compile_definitions(GrassLauncher PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

if (MSVC)
    target_compile_options(GrassLauncher PRIVATE /utf-8 /EHsc /W3)
    target_link_options(GrassLauncher PRIVATE /MANIFEST:EMBED)
    set_property(TARGET GrassLauncher PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_link_libraries(GrassLauncher PRIVATE
        winhttp
        bcrypt
        gdiplus
        dwmapi
        uxtheme
        ole32
        oleaut32
        shell32
        shlwapi
        comctl32
        advapi32
        user32
        gdi32
        iphlpapi
        ws2_32
    )
else()
    target_link_libraries(GrassLauncher PRIVATE
        winhttp
        bcrypt
        gdiplus
        dwmapi
        uxtheme
        ole32
        oleaut32
        shell32
        shlwapi
        comctl32
        advapi32
        user32
        gdi32
        iphlpapi
        ws2_32
    )
endif()

set_target_properties(GrassLauncher PROPERTIES
    OUTPUT_NAME "GrassLauncher"
)
