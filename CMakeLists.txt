# OpenAM-NL3: VST3, AU (macOS), and Standalone synthesizer built with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENAMNL3_JUCE_DIR=/path/to/JUCE
#   cmake --build build --config Release -j 4
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PLUGIN_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
string(STRIP "${PLUGIN_VERSION}" PLUGIN_VERSION)
project(OpenAMNL3 VERSION ${PLUGIN_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options($<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:lambda>)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenAMSuite)

set(OPENAMNL3_JUCE_DIR "" CACHE PATH "Path to local JUCE 8 checkout (empty: fetch from GitHub)")
if(OPENAMNL3_JUCE_DIR)
    add_subdirectory(${OPENAMNL3_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

set(OPENAMNL3_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND OPENAMNL3_FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND OPENAMNL3_FORMATS LV2)
endif()

juce_add_plugin(OpenAMNL3
    PRODUCT_NAME "OpenAM-NL3"
    COMPANY_NAME "Alan Marcero"
    BUNDLE_ID "com.alanmarcero.openamnl3"
    LV2URI "https://github.com/alanmarcero/OpenAM-NL3"
    PLUGIN_MANUFACTURER_CODE Amrc
    PLUGIN_CODE Onl3
    FORMATS ${OPENAMNL3_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    MICROPHONE_PERMISSION_ENABLED FALSE)

juce_add_binary_data(OpenAMNL3Data SOURCES
    fonts/Michroma-Regular.ttf
    fonts/ArchivoSemiCondensed-Bold.ttf
    fonts/ArchivoCondensed-Bold.ttf
    fonts/Jost-Medium.ttf
    fonts/Jost-SemiBold.ttf
    fonts/JetBrainsMono-Medium.ttf
    fonts/OFL-Michroma.txt
    fonts/OFL-Archivo.txt
    fonts/OFL-Jost.txt
    fonts/OFL-JetBrainsMono.txt
    presets/Alan_M_NL3_rev3.syx
    presets/Alan_M_NL2_for_NL3.syx)

set(OPENAMNL3_SOURCES
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/Look.cpp
    src/ui/Render.cpp
    src/ui/EditViews.cpp
    dsp/Nl3Params.cpp
    dsp/Nl3Program.cpp
    dsp/Nl3Syx.cpp
    dsp/Nl3Engine.cpp
    dsp/Nl3Midi.cpp)

target_sources(OpenAMNL3 PRIVATE ${OPENAMNL3_SOURCES})
target_include_directories(OpenAMNL3 PRIVATE dsp src)

target_compile_definitions(OpenAMNL3 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

add_library(nl3_opt_flags INTERFACE)
if(MSVC)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(nl3_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:/O2 /clang:-O3>)
    else()
        target_compile_options(nl3_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:/O2>)
    endif()
else()
    target_compile_options(nl3_opt_flags INTERFACE $<$<NOT:$<CONFIG:Debug>>:-O3>)
endif()

target_link_libraries(OpenAMNL3 PRIVATE
    OpenAMNL3Data
    juce::juce_audio_utils
    $<$<PLATFORM_ID:Linux>:atomic>
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
    nl3_opt_flags)
if(NOT (MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
    target_link_libraries(OpenAMNL3 PUBLIC juce::juce_recommended_lto_flags)
endif()

openam_configure_audio_drivers(OpenAMNL3)
openam_attach_low_latency_standalone(OpenAMNL3 "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
openam_add_clap_target(OpenAMNL3 "com.alanmarcero.openamnl3" instrument synthesizer polyphonic stereo)
openam_sign_macos_bundles(OpenAMNL3)

# Headless deterministic renderer & host/UI verifier: -DOPENAMNL3_SNAPSHOT=ON
option(OPENAMNL3_SNAPSHOT "Build OpenAMNL3Shot deterministic snapshot & UI verification tool" OFF)
if(OPENAMNL3_SNAPSHOT)
    juce_add_console_app(OpenAMNL3Shot PRODUCT_NAME "OpenAMNL3Shot")
    target_sources(OpenAMNL3Shot PRIVATE tools/snapshot.cpp ${OPENAMNL3_SOURCES})
    target_include_directories(OpenAMNL3Shot PRIVATE dsp src)
    target_compile_definitions(OpenAMNL3Shot PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
        JucePlugin_Build_Standalone=0
        JucePlugin_VersionString="${PLUGIN_VERSION}"
        JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(OpenAMNL3Shot PRIVATE
        OpenAMNL3Data
        juce::juce_audio_utils
        $<$<PLATFORM_ID:Linux>:atomic>
        juce::juce_recommended_config_flags)
endif()

# Uniform CTest integration (pure C++17 DSP/MIDI/SysEx tests + optional snapshot verifier)
include(CTest)
if(BUILD_TESTING)
    add_executable(nl3_sysex_tests
        tests/sysex_tests.cpp dsp/Nl3Params.cpp dsp/Nl3Program.cpp dsp/Nl3Syx.cpp)
    target_include_directories(nl3_sysex_tests PRIVATE dsp)
    add_test(NAME sysex_tests COMMAND nl3_sysex_tests)

    add_executable(nl3_midi_tests
        tests/midi_tests.cpp dsp/Nl3Params.cpp dsp/Nl3Midi.cpp)
    target_include_directories(nl3_midi_tests PRIVATE dsp)
    add_test(NAME midi_tests COMMAND nl3_midi_tests)

    add_executable(nl3_engine_tests
        tests/engine_tests.cpp dsp/Nl3Params.cpp dsp/Nl3Program.cpp dsp/Nl3Syx.cpp dsp/Nl3Engine.cpp)
    target_include_directories(nl3_engine_tests PRIVATE dsp)
    target_link_libraries(nl3_engine_tests PRIVATE nl3_opt_flags)
    if(WIN32)
        target_link_options(nl3_engine_tests PRIVATE /STACK:16777216)
    endif()
    add_test(NAME engine_tests COMMAND nl3_engine_tests)

    if(OPENAMNL3_SNAPSHOT AND TARGET OpenAMNL3Shot)
        add_test(NAME host_ui_suite_checks COMMAND OpenAMNL3Shot --verify-only)
    endif()
endif()
