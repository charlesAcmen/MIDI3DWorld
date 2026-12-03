cmake_minimum_required(VERSION 3.20)
project(MIDI3DWorld LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MIDI3D_BUILD_PLAYBACK "Build the miniaudio playback demo" ON)

add_library(midi3d_audio_core INTERFACE)
target_include_directories(midi3d_audio_core INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(midi3d_audio_core INTERFACE cxx_std_20)

add_library(midi3d_signal_source STATIC demos/pcm_playback/signal_generator.cpp)
target_include_directories(midi3d_signal_source PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/demos/pcm_playback")
target_link_libraries(midi3d_signal_source PUBLIC midi3d_audio_core)

if(MIDI3D_BUILD_PLAYBACK)
    enable_language(C)

    include(FetchContent)
    set(MINIAUDIO_BUILD_EXAMPLES OFF)
    set(MINIAUDIO_BUILD_TESTS OFF)
    set(MINIAUDIO_BUILD_TOOLS OFF)
    set(MINIAUDIO_NO_EXTRA_NODES ON)
    set(MINIAUDIO_NO_LIBVORBIS ON)
    set(MINIAUDIO_NO_LIBOPUS ON)
    set(MINIAUDIO_INSTALL OFF)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    # miniaudio v0.11.26; pin the source commit and verify the downloaded archive hash.
    FetchContent_Declare(miniaudio
        URL "https://codeload.github.com/mackron/miniaudio/tar.gz/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6"
        URL_HASH SHA256=b142cefa199ec27cfe77c5da7514d4a82fdc208444dd0abef947efeada14b60d
        TLS_VERIFY ON
    )
    FetchContent_MakeAvailable(miniaudio)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(Threads REQUIRED)
        target_link_libraries(miniaudio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
    endif()

    add_library(midi3d_audio_output STATIC src/output/playback_device.cpp)
    target_link_libraries(midi3d_audio_output PUBLIC midi3d_audio_core PRIVATE miniaudio)

    add_library(midi3d_demo_application STATIC demos/pcm_playback/demo_application.cpp)
    target_include_directories(midi3d_demo_application PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/demos/pcm_playback")
    target_link_libraries(midi3d_demo_application PUBLIC midi3d_audio_output midi3d_signal_source)

    add_executable(pcm_playback demos/pcm_playback/main.cpp)
    target_link_libraries(pcm_playback PRIVATE midi3d_demo_application)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(pcm_tests tests/pcm_tests.cpp)
    target_link_libraries(pcm_tests PRIVATE midi3d_signal_source)
    add_test(NAME pcm_fundamentals COMMAND pcm_tests)
    if(MIDI3D_BUILD_PLAYBACK)
        add_test(NAME pcm_null_playback COMMAND pcm_playback --null --seconds 1 --signal noise)
        set_tests_properties(pcm_null_playback PROPERTIES TIMEOUT 10)
    endif()
endif()
