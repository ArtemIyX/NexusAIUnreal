include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")
function(nexus_link_goap target visibility)
    if(NOT TARGET NexusGOAP)
        get_filename_component(goap "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../../Source/NexusGOAP" ABSOLUTE)
        add_library(NexusGOAP STATIC
            "${goap}/Private/GoapActionFilter.cpp" "${goap}/Private/GoapActionGroups.cpp"
            "${goap}/Private/GoapPlanner.cpp" "${goap}/Private/GoapPlannerExpansion.cpp"
            "${goap}/Private/GoapPlannerSearch.cpp" "${goap}/Private/GoapPlannerTransitions.cpp"
            "${goap}/Private/GoapPlannerValidation.cpp" "${goap}/Private/GoapTransitionGroups.cpp"
            "${goap}/Private/GoapWorkspace.cpp" "${goap}/Private/GoapPreparation.cpp"
            "${goap}/Private/GoapActionSet.cpp")
        target_compile_features(NexusGOAP PUBLIC cxx_std_20)
        target_compile_definitions(NexusGOAP PUBLIC NEXUSGOAP_API= PRIVATE NEXUSGOAP_INSIGHTS=0)
        target_include_directories(NexusGOAP PUBLIC "${goap}/Public" PRIVATE "${goap}/Private")
        nexus_link_runtime_support(NexusGOAP PUBLIC)
        nexus_compile_without_exceptions(NexusGOAP)
    endif()
    target_link_libraries(${target} ${visibility} NexusGOAP)
endfunction()
