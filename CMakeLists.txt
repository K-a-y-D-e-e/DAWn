cmake_minimum_required(VERSION 3.22)

project(AIDrivenDAW VERSION 0.1.0 LANGUAGES C CXX)

# Tracktion Engine requires C++20.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static MSVC runtime, matching the Tracktion Engine examples.
# Must be set before any target is defined.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(TRACKTION_DIR "${CMAKE_CURRENT_SOURCE_DIR}/modules/tracktion_engine")

if(NOT EXISTS "${TRACKTION_DIR}/modules/juce/CMakeLists.txt")
    message(FATAL_ERROR
        "JUCE is missing. Run: git submodule update --init --recursive")
endif()

# Tracktion's own CMakeLists adds its bundled JUCE and registers its modules.
set(TE_ADD_EXAMPLES OFF CACHE BOOL "Add the Tracktion example targets" FORCE)
add_subdirectory("${TRACKTION_DIR}" "${CMAKE_BINARY_DIR}/tracktion_engine" EXCLUDE_FROM_ALL)

juce_add_gui_app(AIDrivenDAW
    PRODUCT_NAME "AIDrivenDAW"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

juce_generate_juce_header(AIDrivenDAW)

target_sources(AIDrivenDAW PRIVATE
    src/Main.cpp
    src/PatternSerializer.cpp
    src/ProjectSerializer.cpp
    src/PatternPlayback.cpp
    src/Sequence.cpp
    src/BeatExporter.cpp
    src/PianoRollComponent.cpp
    src/PlaylistComponent.cpp
    src/MixerComponent.cpp
    src/StudioLookAndFeel.cpp)

target_compile_definitions(AIDrivenDAW PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0)

target_link_libraries(AIDrivenDAW
    PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Tests: cmake --build build --config Release --target AIDrivenDAWTests, then run ctest.
juce_add_console_app(AIDrivenDAWTests
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)
set_target_properties(AIDrivenDAWTests PROPERTIES EXCLUDE_FROM_ALL TRUE)

juce_generate_juce_header(AIDrivenDAWTests)

target_sources(AIDrivenDAWTests PRIVATE
    tests/TestMain.cpp
    tests/ExportTests.cpp
    tests/MixerTests.cpp
    tests/PianoRollTests.cpp
    tests/PlaylistTests.cpp
    tests/PlaybackTests.cpp
    tests/ProjectSerializerTests.cpp
    src/PatternSerializer.cpp
    src/ProjectSerializer.cpp
    src/PatternPlayback.cpp
    src/Sequence.cpp
    src/BeatExporter.cpp
    src/PianoRollComponent.cpp
    src/PlaylistComponent.cpp
    src/MixerComponent.cpp
    src/StudioLookAndFeel.cpp)

target_include_directories(AIDrivenDAWTests PRIVATE src)

target_compile_definitions(AIDrivenDAWTests PRIVATE
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0)

target_link_libraries(AIDrivenDAWTests
    PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

enable_testing()
add_test(NAME AIDrivenDAWTests COMMAND AIDrivenDAWTests)

# The app targets Windows. Linux builds are for automated checks, and need libatomic.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(AIDrivenDAW PRIVATE atomic)
    target_link_libraries(AIDrivenDAWTests PRIVATE atomic)
endif()
