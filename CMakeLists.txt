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
    src/BassPlugin.cpp
    src/PianoPlugin.cpp
    src/GeneratedBeat.cpp
    src/CoProducerClient.cpp
    src/CoProducerPanel.cpp
    src/Sequence.cpp
    src/BeatExporter.cpp
    src/PianoRollComponent.cpp
    src/PlaylistComponent.cpp
    src/MixerComponent.cpp
    src/PluginRack.cpp
    src/PluginPanel.cpp
    src/PluginWindows.cpp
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
    tests/CoProducerTests.cpp
    tests/ExportTests.cpp
    tests/InstalledAppTests.cpp
    tests/MixerTests.cpp
    tests/PianoRollTests.cpp
    tests/PlaylistTests.cpp
    tests/PluginTests.cpp
    tests/PlaybackTests.cpp
    tests/ProjectSerializerTests.cpp
    src/PatternSerializer.cpp
    src/ProjectSerializer.cpp
    src/PatternPlayback.cpp
    src/BassPlugin.cpp
    src/PianoPlugin.cpp
    src/GeneratedBeat.cpp
    src/CoProducerClient.cpp
    src/CoProducerPanel.cpp
    src/Sequence.cpp
    src/BeatExporter.cpp
    src/PianoRollComponent.cpp
    src/PlaylistComponent.cpp
    src/MixerComponent.cpp
    src/PluginRack.cpp
    src/PluginPanel.cpp
    src/PluginWindows.cpp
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

# Plugins for the tests to host.
foreach(plugin Effect Synth)
    if(plugin STREQUAL "Synth")
        set(is_synth TRUE)
        set(plugin_code Tsyn)
    else()
        set(is_synth FALSE)
        set(plugin_code Teff)
    endif()

    juce_add_plugin(AIDrivenDAWTest${plugin}
        PRODUCT_NAME "Test ${plugin}"
        COMPANY_NAME "AI Driven DAW Tests"
        PLUGIN_MANUFACTURER_CODE Addt
        PLUGIN_CODE ${plugin_code}
        FORMATS VST3
        IS_SYNTH ${is_synth}
        NEEDS_MIDI_INPUT ${is_synth}
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_AUTO_MANIFEST FALSE)

    target_sources(AIDrivenDAWTest${plugin} PRIVATE tests/plugins/TestPlugin.cpp)
    target_compile_definitions(AIDrivenDAWTest${plugin} PUBLIC JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(AIDrivenDAWTest${plugin}
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags)

    set_target_properties(AIDrivenDAWTest${plugin} AIDrivenDAWTest${plugin}_VST3 PROPERTIES EXCLUDE_FROM_ALL TRUE)
    add_dependencies(AIDrivenDAWTests AIDrivenDAWTest${plugin}_VST3)
    string(TOUPPER ${plugin} plugin_upper)
    target_compile_definitions(AIDrivenDAWTests PRIVATE
        TEST_${plugin_upper}_PLUGIN="$<GENEX_EVAL:$<TARGET_PROPERTY:AIDrivenDAWTest${plugin}_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
endforeach()

# The built-in instruments load their sounds from a folder next to the program.
foreach(target AIDrivenDAW AIDrivenDAWTests)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/instruments" "$<TARGET_FILE_DIR:${target}>/instruments"
        VERBATIM)
endforeach()

enable_testing()
add_test(NAME AIDrivenDAWTests COMMAND AIDrivenDAWTests)

# The app targets Windows. Linux builds are for automated checks, and need libatomic.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(AIDrivenDAW PRIVATE atomic)
    target_link_libraries(AIDrivenDAWTests PRIVATE atomic)
endif()
