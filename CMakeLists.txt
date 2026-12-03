cmake_minimum_required(VERSION 3.22)

project(App2DAWLink VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
    message(FATAL_ERROR "App2DAW Link uses the Windows application-loopback API and builds on Windows only.")
endif()

# JUCE: use external/JUCE if present (local clone), otherwise fetch the pinned
# release, so a fresh checkout builds without extra steps.
set(A2D_JUCE_VERSION 8.0.9)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
    add_subdirectory(external/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${A2D_JUCE_VERSION}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Optional: point this at an extracted Steinberg ASIO SDK to enable ASIO in the standalone app.
set(A2D_ASIO_SDK_DIR "" CACHE PATH "Path to the Steinberg ASIO SDK (optional)")

# Copy the VST3 into C:\Program Files\Common Files\VST3 after building (needs admin rights).
option(A2D_COPY_VST3 "Copy the VST3 to the system VST3 folder after build" OFF)

juce_add_plugin(App2DAWLink
    COMPANY_NAME "App2DAW"
    COMPANY_WEBSITE ""
    PLUGIN_MANUFACTURER_CODE A2Dw
    PLUGIN_CODE A2Dl
    FORMATS VST3 Standalone
    PRODUCT_NAME "App2DAW Link"
    DESCRIPTION "Capture audio from any Windows app and process it in real time"
    VST3_CATEGORIES Fx Tools
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${A2D_COPY_VST3}
    MICROPHONE_PERMISSION_ENABLED FALSE)

target_sources(App2DAWLink PRIVATE
    src/capture/ProcessLoopbackCapture.cpp
    src/capture/AudioSessions.cpp
    src/capture/CaptureController.cpp
    src/capture/VolumeWatchdog.cpp
    src/dsp/FxChain.cpp
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/A2DLookAndFeel.cpp)

target_include_directories(App2DAWLink PRIVATE src)

target_compile_definitions(App2DAWLink PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    NOMINMAX
    UNICODE
    _UNICODE)

if(A2D_ASIO_SDK_DIR)
    target_compile_definitions(App2DAWLink PUBLIC JUCE_ASIO=1)
    target_include_directories(App2DAWLink PUBLIC "${A2D_ASIO_SDK_DIR}/common")
endif()

target_link_libraries(App2DAWLink
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        ole32 mmdevapi version
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Small console tool that exercises the capture engine without JUCE.
add_executable(a2d_probe tools/probe/probe.cpp src/capture/ProcessLoopbackCapture.cpp src/capture/AudioSessions.cpp)
target_compile_definitions(a2d_probe PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(a2d_probe PRIVATE ole32 mmdevapi version)

# End-to-end engine test (runs the real processor against a tone-playing helper process).
add_executable(a2d_engine_test tools/test/engine_test.cpp)
target_include_directories(a2d_engine_test PRIVATE $<TARGET_PROPERTY:App2DAWLink,INCLUDE_DIRECTORIES>)
target_compile_definitions(a2d_engine_test PRIVATE $<TARGET_PROPERTY:App2DAWLink,COMPILE_DEFINITIONS>)
target_link_libraries(a2d_engine_test PRIVATE App2DAWLink)

# Renders the editor to a PNG for layout checks.
add_executable(a2d_ui_snapshot tools/test/ui_snapshot.cpp)
target_include_directories(a2d_ui_snapshot PRIVATE $<TARGET_PROPERTY:App2DAWLink,INCLUDE_DIRECTORIES>)
target_compile_definitions(a2d_ui_snapshot PRIVATE $<TARGET_PROPERTY:App2DAWLink,COMPILE_DEFINITIONS>)
target_link_libraries(a2d_ui_snapshot PRIVATE App2DAWLink)

# Helper that loops a WAV under its own executable name (target app for the safety test).
add_executable(a2d_tone tools/test/tone_player.cpp)
target_compile_definitions(a2d_tone PRIVATE UNICODE _UNICODE NOMINMAX)

# Volume-safety test: two instances, toggling, app restart, host killed (watchdog).
add_executable(a2d_safety_test tools/test/safety_test.cpp)
target_include_directories(a2d_safety_test PRIVATE $<TARGET_PROPERTY:App2DAWLink,INCLUDE_DIRECTORIES>)
target_compile_definitions(a2d_safety_test PRIVATE $<TARGET_PROPERTY:App2DAWLink,COMPILE_DEFINITIONS>)
target_link_libraries(a2d_safety_test PRIVATE App2DAWLink)
add_dependencies(a2d_safety_test a2d_tone App2DAWLink_VST3)