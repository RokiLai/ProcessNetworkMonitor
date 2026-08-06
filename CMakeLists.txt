cmake_minimum_required(VERSION 3.24)

project(ProcessNetworkMonitor VERSION 0.3.3 LANGUAGES CXX)

enable_testing()

add_library(ProcessNetworkMonitor SHARED
    src/DiagnosticLog.cpp
    src/DiagnosticLog.h
    src/Plugin.cpp
    src/Plugin.h
    src/PluginSettings.cpp
    src/PluginSettings.h
    src/SettingsDialog.cpp
    src/SettingsDialog.h
    src/FlyoutWindow.cpp
    src/FlyoutWindow.h
    src/NetworkAlgorithms.cpp
    src/NetworkAlgorithms.h
    src/NetworkCollector.cpp
    src/NetworkCollector.h
    src/NetworkEventParser.cpp
    src/NetworkEventParser.h
    src/NetworkModels.h
    src/NetworkConnections.cpp
    src/NetworkConnections.h
    src/ConnectionDetailsDialog.cpp
    src/ConnectionDetailsDialog.h
)

target_compile_features(ProcessNetworkMonitor PRIVATE cxx_std_20)
target_compile_definitions(ProcessNetworkMonitor PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)
target_include_directories(ProcessNetworkMonitor PRIVATE include src)
target_link_libraries(ProcessNetworkMonitor PRIVATE user32 gdi32 dwmapi advapi32 gdiplus uxtheme shell32 ole32 iphlpapi ws2_32 comctl32)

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
    src/DiagnosticLog.cpp
    src/DiagnosticLog.h
    src/NetworkAlgorithms.cpp
    src/NetworkAlgorithms.h
    src/NetworkCollector.cpp
    src/NetworkCollector.h
    src/NetworkEventParser.cpp
    src/NetworkEventParser.h
    src/NetworkModels.h
)
target_compile_features(CollectorSmoke PRIVATE cxx_std_20)
target_compile_definitions(CollectorSmoke PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(CollectorSmoke PRIVATE src)
target_link_libraries(CollectorSmoke PRIVATE advapi32)

if(MSVC)
    target_compile_options(CollectorSmoke PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()

add_executable(NetworkCoreTests
    tests/NetworkCoreTests.cpp
    src/NetworkAlgorithms.cpp
    src/NetworkAlgorithms.h
    src/NetworkEventParser.cpp
    src/NetworkEventParser.h
    src/NetworkModels.h
    src/NetworkConnections.cpp
    src/NetworkConnections.h
)
target_compile_features(NetworkCoreTests PRIVATE cxx_std_20)
target_compile_definitions(NetworkCoreTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(NetworkCoreTests PRIVATE src)
target_link_libraries(NetworkCoreTests PRIVATE advapi32 iphlpapi ws2_32)
add_test(NAME NetworkCoreTests COMMAND NetworkCoreTests)

if(MSVC)
    target_compile_options(NetworkCoreTests PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()

add_executable(SettingsDialogSmoke
    tests/SettingsDialogSmoke.cpp
    src/SettingsDialog.cpp
    src/SettingsDialog.h
    src/PluginSettings.cpp
    src/PluginSettings.h
    src/DiagnosticLog.cpp
    src/DiagnosticLog.h
)
target_compile_features(SettingsDialogSmoke PRIVATE cxx_std_20)
target_compile_definitions(SettingsDialogSmoke PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(SettingsDialogSmoke PRIVATE src)
target_link_libraries(SettingsDialogSmoke PRIVATE user32 shell32 ole32 dwmapi)

if(MSVC)
    target_compile_options(SettingsDialogSmoke PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()
