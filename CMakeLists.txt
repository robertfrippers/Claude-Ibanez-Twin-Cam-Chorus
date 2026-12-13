cmake_minimum_required(VERSION 3.22)

project(TwinCam VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Use a local JUCE checkout with -DJUCE_DIR=/path/to/JUCE, otherwise it is downloaded.
set(JUCE_DIR "" CACHE PATH "Path to an existing JUCE 9 checkout")
if(JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(TwinCam
    PRODUCT_NAME "Twin Cam Chorus"
    COMPANY_NAME "TwinCam Audio"
    BUNDLE_ID com.twincamaudio.twincamchorus
    PLUGIN_MANUFACTURER_CODE Tcau
    PLUGIN_CODE Tc10
    FORMATS Standalone VST3
    VST3_CATEGORIES Fx Modulation
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Twin Cam Chorus needs audio input to process your instrument."
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(TwinCam PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp)

target_compile_definitions(TwinCam PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(WIN32)
    # Low-latency ASIO drivers in the standalone app (headers ship with JUCE).
    target_compile_definitions(TwinCam PUBLIC JUCE_ASIO=1)
endif()

# Only for headless Linux build machines without the audio / X extension headers.
option(MW_LINUX_MINIMAL "Build on Linux without ALSA, JACK and optional X11 extensions" OFF)
if(MW_LINUX_MINIMAL)
    target_compile_definitions(TwinCam PUBLIC
        JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0
        JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
endif()

target_link_libraries(TwinCam
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(MW_BUILD_TESTS "Build the offline test program" OFF)
if(MW_BUILD_TESTS)
    juce_add_console_app(TwinCamTests PRODUCT_NAME "TwinCamTests")
    target_sources(TwinCamTests PRIVATE Tests.cpp)
    target_include_directories(TwinCamTests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:TwinCam,INCLUDE_DIRECTORIES>)
    target_compile_definitions(TwinCamTests PRIVATE
        $<TARGET_PROPERTY:TwinCam,COMPILE_DEFINITIONS>)
    target_link_libraries(TwinCamTests PRIVATE TwinCam juce::juce_recommended_config_flags)
    target_compile_definitions(TwinCamTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
    target_compile_definitions(TwinCam PUBLIC JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
