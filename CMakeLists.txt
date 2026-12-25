cmake_minimum_required(VERSION 3.22)
project(AQOREA VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Use a local JUCE checkout with -DJUCE_DIR=..., otherwise fetch the pinned commit (tag 8.0.10).
set(JUCE_DIR "" CACHE PATH "Path to a JUCE 8 checkout")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 3af3ce009f6a02f6fa651008fffb5b41743a9fab)
    FetchContent_MakeAvailable(juce)
endif()

# -DAQ_SANITIZE=address,undefined or thread (GCC and Clang, for testing only).
set(AQ_SANITIZE "" CACHE STRING "Sanitizers to build with")
if(AQ_SANITIZE)
    add_compile_options(-fsanitize=${AQ_SANITIZE} -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${AQ_SANITIZE})
endif()

set(AQ_DEFS JUCE_USE_MP3AUDIOFORMAT=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
set(AQ_CORE src/core/Analyzer.cpp src/core/AudioIO.cpp)

option(AQ_BUILD_TESTS "Build the test programs" ON)
if(AQ_BUILD_TESTS)
    enable_testing()
    juce_add_console_app(aq_tests PRODUCT_NAME aq_tests)
    target_sources(aq_tests PRIVATE tests/EngineTests.cpp ${AQ_CORE})
    target_include_directories(aq_tests PRIVATE src/core)
    target_compile_definitions(aq_tests PRIVATE ${AQ_DEFS} AQ_MANIFEST="${CMAKE_CURRENT_SOURCE_DIR}/tests/manifest.csv")
    target_link_libraries(aq_tests PRIVATE juce::juce_audio_formats juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_test(NAME engine COMMAND aq_tests)
endif()

include(cmake/plugin.cmake OPTIONAL)
