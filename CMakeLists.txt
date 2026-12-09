cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbKeyFinder VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

pb_add_plugin(PbKeyFinder
    NAME        "FH Key Finder"
    CODE        Kyfd
    PRO
    CATEGORIES  Fx Analyzer
    SOURCES     Source/KeyAnalyzer.cpp Source/KeyEngine.cpp Source/Plugin.cpp
    DSP_SOURCES Source/KeyAnalyzer.cpp Source/KeyEngine.cpp
    TEST        Tests/KeyFinderTest.cpp
    STRINGS     Source/Strings.cpp)

design_system_add_test()

# Datei-Analyse: auch MP3 lesen (JUCE-eigener Decoder)
target_compile_definitions(PbKeyFinder PRIVATE JUCE_USE_MP3AUDIOFORMAT=1)
