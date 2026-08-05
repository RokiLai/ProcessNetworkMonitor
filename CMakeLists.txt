cmake_minimum_required(VERSION 3.24)

project(ProcessNetworkMonitor VERSION 0.1.0 LANGUAGES CXX)

add_library(ProcessNetworkMonitor SHARED
    src/Plugin.cpp
    src/Plugin.h
    src/FlyoutWindow.cpp
    src/FlyoutWindow.h
    src/NetworkCollector.cpp
    src/NetworkCollector.h
    src/NetworkModels.h
)

target_compile_features(ProcessNetworkMonitor PRIVATE cxx_std_20)
target_compile_definitions(ProcessNetworkMonitor PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)
target_include_directories(ProcessNetworkMonitor PRIVATE include src)
target_link_libraries(ProcessNetworkMonitor PRIVATE user32 gdi32 dwmapi advapi32 gdiplus uxtheme)

if(MSVC)
    target_compile_options(ProcessNetworkMonitor PRIVATE /W4 /permissive- /utf-8 /EHsc)
    target_link_options(ProcessNetworkMonitor PRIVATE /INCREMENTAL:NO)
endif()

set_target_properties(ProcessNetworkMonitor PROPERTIES
    OUTPUT_NAME "ProcessNetworkMonitor"
    PREFIX ""
)

add_executable(CollectorSmoke
    tests/CollectorSmoke.cpp
    src/NetworkCollector.cpp
    src/NetworkCollector.h
    src/NetworkModels.h
)
target_compile_features(CollectorSmoke PRIVATE cxx_std_20)
target_compile_definitions(CollectorSmoke PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(CollectorSmoke PRIVATE src)
target_link_libraries(CollectorSmoke PRIVATE advapi32)

if(MSVC)
    target_compile_options(CollectorSmoke PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()
