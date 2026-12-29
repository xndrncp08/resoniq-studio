# Recording, practice tools and analysis: everything Studio adds around the
# tone engine. It knows nothing of NAM or the plugin, so it builds and tests
# alone in seconds:
#
#   script/test-studio.sh ['Gtest.Filter*']
#
# The plugin adds this folder and links ResoniqStudio, an interface target:
# like a JUCE module, its sources compile into whatever links it.
cmake_minimum_required(VERSION 3.22.1)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "")
    find_program(_ccache ccache)
    if (_ccache)
        set(CMAKE_C_COMPILER_LAUNCHER ${_ccache})
        set(CMAKE_CXX_COMPILER_LAUNCHER ${_ccache})
    endif()
    project(ResoniqStudioModules VERSION 1.0.0 LANGUAGES C CXX OBJC OBJCXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(STUDIO_STANDALONE ON)
    add_subdirectory(../libs/juce juce EXCLUDE_FROM_ALL)
    add_subdirectory(../libs/googletest googletest EXCLUDE_FROM_ALL)
endif()

file(GLOB_RECURSE STUDIO_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(ResoniqStudio INTERFACE)
target_sources(ResoniqStudio INTERFACE ${STUDIO_SOURCES})
target_include_directories(ResoniqStudio INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

if (STUDIO_STANDALONE)
    file(GLOB_RECURSE STUDIO_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp)
    juce_add_console_app(StudioTests PRODUCT_NAME "StudioTests")
    target_sources(StudioTests PRIVATE ${STUDIO_TESTS})
    target_include_directories(StudioTests PRIVATE tests)
    target_compile_definitions(StudioTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        STUDIO_TEST_FILES="${CMAKE_CURRENT_SOURCE_DIR}/tests/files")
    target_link_libraries(StudioTests PRIVATE ResoniqStudio
        juce::juce_audio_basics juce::juce_audio_formats juce::juce_core juce::juce_data_structures
        juce::juce_dsp juce::juce_events
        GTest::gtest
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
