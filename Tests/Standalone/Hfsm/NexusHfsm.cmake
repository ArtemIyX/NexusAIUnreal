include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")
function(nexus_link_hfsm target visibility)
    if(NOT TARGET NexusHFSM)
        get_filename_component(hfsm "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../../Source/NexusHFSM" ABSOLUTE)
        add_library(NexusHFSM STATIC
            "${hfsm}/Private/HfsmInstance.cpp" "${hfsm}/Private/HfsmPreparation.cpp"
            "${hfsm}/Private/HfsmProgram.cpp" "${hfsm}/Private/HfsmProgramHierarchy.cpp"
            "${hfsm}/Private/HfsmProgramValidation.cpp" "${hfsm}/Private/HfsmReadyFilter.cpp"
            "${hfsm}/Private/HfsmRuntime.cpp" "${hfsm}/Private/HfsmRuntimePath.cpp"
            "${hfsm}/Private/HfsmRuntimeSelection.cpp" "${hfsm}/Private/HfsmRuntimeTick.cpp")
        target_compile_features(NexusHFSM PUBLIC cxx_std_20)
        target_compile_definitions(NexusHFSM PUBLIC NEXUSHFSM_API= PRIVATE NEXUSHFSM_INSIGHTS=0)
        target_include_directories(NexusHFSM PUBLIC "${hfsm}/Public" PRIVATE "${hfsm}/Private")
        nexus_link_runtime_support(NexusHFSM PUBLIC)
        nexus_compile_without_exceptions(NexusHFSM)
        if(MSVC)
            target_compile_options(NexusHFSM PRIVATE /W4)
        else()
            target_compile_options(NexusHFSM PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endif()
    target_link_libraries(${target} ${visibility} NexusHFSM)
endfunction()
