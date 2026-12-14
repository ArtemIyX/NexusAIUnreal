include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")
function(vision_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict /W4)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic)
    endif()
endfunction()
function(nexus_define_vision)
    if(TARGET NexusVision)
        return()
    endif()
    if(NOT TARGET NexusFoliage)
        add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Foliage" "${CMAKE_CURRENT_BINARY_DIR}/nexus_foliage")
    endif()
    get_filename_component(vision_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../.." ABSOLUTE)
    set(NEXUS_VISION "${vision_root}/Source/NexusVision")
    set(VISION_PRIVATE "${NEXUS_VISION}/Private/Vision")
    add_library(NexusVision STATIC
    "${VISION_PRIVATE}/Vision.cpp"
    "${VISION_PRIVATE}/VisionMath.cpp"
    "${VISION_PRIVATE}/VisionStorage.cpp"
    "${VISION_PRIVATE}/VisionTrace.cpp"
    "${VISION_PRIVATE}/VisionInsights.cpp"
    "${VISION_PRIVATE}/Selection/VisionCandidates.cpp"
    "${VISION_PRIVATE}/Selection/VisionSelection.cpp"
    "${VISION_PRIVATE}/Scheduling/VisionScheduling.cpp"
    "${VISION_PRIVATE}/Scheduling/VisionResults.cpp"
    "${VISION_PRIVATE}/Detection/VisionDetection.cpp"
    "${VISION_PRIVATE}/Integration/VisionTransmittancePort.cpp"
    "${VISION_PRIVATE}/Integration/VisionTransmittanceState.cpp"
    "${VISION_PRIVATE}/Integration/VisionTransmittanceChildren.cpp"
    "${VISION_PRIVATE}/Integration/VisionTransmittanceJoin.cpp")
    target_link_libraries(NexusVision PRIVATE NexusFoliage)
    target_compile_features(NexusVision PUBLIC cxx_std_20)
    target_include_directories(NexusVision PUBLIC "${NEXUS_VISION}/Public" PRIVATE "${VISION_PRIVATE}")
    nexus_link_runtime_support(NexusVision PUBLIC)
    vision_precise(NexusVision)
    nexus_compile_without_exceptions(NexusVision)
endfunction()
function(nexus_link_vision target visibility)
    nexus_define_vision()
    target_link_libraries(${target} ${visibility} NexusVision)
endfunction()
