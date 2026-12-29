# RigBench: callback-time benchmark for the whole processor (rig_bench.cpp).
# Not part of a normal build and never shipped:
#   cmake --build build --target RigBench
#   build/test/bench/RigBench_artefacts/Release/RigBench > bench.json
#
# Everything it compiles and links is read off DspTests, so the folder drops
# into any older checkout that has that target: copy test/bench there and add
# `add_subdirectory(bench)` to test/CMakeLists.txt.
juce_add_console_app(RigBench PRODUCT_NAME "RigBench")
set_target_properties(RigBench PROPERTIES EXCLUDE_FROM_ALL TRUE)

get_target_property(plugin_sources DspTests SOURCES)
list(FILTER plugin_sources INCLUDE REGEX "\\.\\./plugin/src/")
list(TRANSFORM plugin_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/../")
target_sources(RigBench PRIVATE rig_bench.cpp ${plugin_sources})

target_include_directories(RigBench PRIVATE
    $<TARGET_PROPERTY:DspTests,INCLUDE_DIRECTORIES>)
target_compile_definitions(RigBench PRIVATE
    HEADLESS=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_WEBP=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    NAM_ENABLE_A2_FAST
    T3K_TEST_FILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../files"
    T3K_NAM_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../plugin/NeuralAmpModelerCore/example_models")

get_target_property(dsp_tests_libraries DspTests LINK_LIBRARIES)
list(REMOVE_ITEM dsp_tests_libraries GTest::gtest)
target_link_libraries(RigBench PRIVATE ${dsp_tests_libraries})
add_dependencies(RigBench NAM)
