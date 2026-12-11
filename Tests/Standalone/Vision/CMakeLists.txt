cmake_minimum_required(VERSION 3.20)
project(NexusVision LANGUAGES CXX)

include(CTest)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_VISION "${NEXUS_ROOT}/Source/NexusVision")
set(VISION_PRIVATE "${NEXUS_VISION}/Private/Vision")

function(vision_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict /W4)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic)
    endif()
endfunction()

if(NOT TARGET NexusFoliage)
    add_subdirectory("../Foliage" "${CMAKE_CURRENT_BINARY_DIR}/foliage")
endif()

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

if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_library(VisionFixtures STATIC Fixtures/ScriptedVisionRayPort.cpp Fixtures/VisionScene.cpp Fixtures/VisionFixture.cpp)
    target_link_libraries(VisionFixtures PUBLIC NexusVision)
    target_include_directories(VisionFixtures PUBLIC Fixtures)
    vision_precise(VisionFixtures)

    set(ALLOCATION_PROBE "${CMAKE_CURRENT_LIST_DIR}/../Attention/Fixtures")
    foreach(test IN ITEMS VisionSelectionTest VisionAsyncTest VisionDetectionTest VisionAllocationTest)
        add_executable(${test} "${test}.cpp")
        target_link_libraries(${test} PRIVATE VisionFixtures)
        vision_precise(${test})
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    add_executable(VisionBenchmark VisionBenchmark.cpp "${ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_link_libraries(VisionBenchmark PRIVATE VisionFixtures)
    target_include_directories(VisionBenchmark PRIVATE "${ALLOCATION_PROBE}")
    vision_precise(VisionBenchmark)
    target_sources(VisionAllocationTest PRIVATE "${ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(VisionAllocationTest PRIVATE "${ALLOCATION_PROBE}")
    add_test(NAME VisionTruthIsolation
        COMMAND "${CMAKE_COMMAND}" "-DNEXUS_ROOT=${NEXUS_ROOT}" -P "${CMAKE_CURRENT_LIST_DIR}/CheckVisionIsolation.cmake")
endif()
