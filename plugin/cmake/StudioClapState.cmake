# The pinned wrapper assumes every nonempty JUCE state succeeded. Adapt only
# its stateLoad call in the build tree and fail loudly on dependency drift.
get_target_property(_clap_root clap_juce_sources CLAP_JUCE_SOURCE_DIR)
set(_src "${_clap_root}/src/wrapper")
set(_out "${CMAKE_CURRENT_BINARY_DIR}/studio-clap")
file(READ "${_src}/clap-juce-wrapper.cpp" _wrapper)
set(_call [=[processor->setStateInformation(chunkMemory.getData(), (int)chunkMemory.getSize());
        chunkMemory.reset();
        return true;]=])
set(_hook [=[const bool restored = loadStudioClapState(*processor, chunkMemory.getData(), chunkMemory.getSize());
        chunkMemory.reset();
        return restored;]=])
string(REPLACE "${_call}" "${_hook}" _patched "${_wrapper}")
if(_patched STREQUAL _wrapper)
    message(FATAL_ERROR "Review Studio CLAP state adapter against the new wrapper")
endif()
set(_cpp "${_out}/clap-juce-wrapper.cpp")
file(CONFIGURE OUTPUT "${_cpp}" CONTENT
[=[#include "StudioClapState.h"
@_patched@]=] @ONLY)
target_include_directories(clap_juce_sources INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(APPLE)
    configure_file("${_src}/clap-juce-mac.mm" "${_out}/clap-juce-mac.mm" COPYONLY)
    set(_cpp "${_out}/clap-juce-mac.mm")
endif()
set_property(TARGET clap_juce_sources PROPERTY INTERFACE_SOURCES "${_cpp}")
