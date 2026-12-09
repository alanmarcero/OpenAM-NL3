cmake_minimum_required(VERSION 3.22)
project(OpenAM_NL3_Tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_executable(sysex_tests
    sysex_tests.cpp
    ../dsp/Nl3Params.cpp
    ../dsp/Nl3Program.cpp
    ../dsp/Nl3Syx.cpp
)
target_include_directories(sysex_tests PRIVATE ../dsp)

add_executable(engine_tests
    engine_tests.cpp
    ../dsp/Nl3Params.cpp
    ../dsp/Nl3Program.cpp
    ../dsp/Nl3Syx.cpp
    ../dsp/Nl3Engine.cpp
)
target_include_directories(engine_tests PRIVATE ../dsp)
if(MSVC)
    target_compile_options(engine_tests PRIVATE /O2)
else()
    target_compile_options(engine_tests PRIVATE -O2)
endif()

add_executable(midi_tests
    midi_tests.cpp
    ../dsp/Nl3Params.cpp
    ../dsp/Nl3Midi.cpp
)
target_include_directories(midi_tests PRIVATE ../dsp)
