cmake_minimum_required(VERSION 3.20)
project(NexusUtilityStandalone LANGUAGES CXX)

include(CTest)
include(../NexusRuntimeCompile.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NEXUSUTILITY_DISABLE_SIMD "Force portable scalar scoring for every batch" OFF)
get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_UTILITY "${NEXUS_ROOT}/Source/NexusUtility")
file(GLOB_RECURSE NEXUS_UTILITY_SOURCES CONFIGURE_DEPENDS "${NEXUS_UTILITY}/Private/Utility/*.cpp")

function(utility_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict /W4)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(NexusUtility STATIC ${NEXUS_UTILITY_SOURCES})
target_compile_features(NexusUtility PUBLIC cxx_std_20)
target_include_directories(NexusUtility PUBLIC "${NEXUS_UTILITY}/Public")
target_compile_definitions(NexusUtility PUBLIC NEXUSUTILITY_API= PRIVATE NEXUSUTILITY_STANDALONE=1)
if(NEXUSUTILITY_DISABLE_SIMD)
    target_compile_definitions(NexusUtility PRIVATE NEXUSUTILITY_DISABLE_SIMD=1)
endif()
nexus_compile_without_exceptions(NexusUtility)
nexus_link_runtime_support(NexusUtility PUBLIC)
utility_precise(NexusUtility)

if(BUILD_TESTING)
    set(ALLOCATION_PROBE "${CMAKE_CURRENT_LIST_DIR}/../Attention/Fixtures")
    foreach(target IN ITEMS UtilityReplayTest UtilityBenchmark)
        add_executable(${target}
            "${target}.cpp"
            UtilityWorkloadAgent.cpp
            UtilityWorkloadProfile.cpp
            "${ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
        target_include_directories(${target} PRIVATE "${ALLOCATION_PROBE}")
        target_link_libraries(${target} PRIVATE NexusUtility)
        utility_precise(${target})
    endforeach()
    add_executable(UtilityPreparationTest UtilityPreparationTest.cpp)
    target_link_libraries(UtilityPreparationTest PRIVATE NexusUtility)
    nexus_compile_without_exceptions(UtilityPreparationTest)
    utility_precise(UtilityPreparationTest)

    add_test(NAME UtilityReplayTest COMMAND UtilityReplayTest)
    add_test(NAME UtilityPreparationTest COMMAND UtilityPreparationTest)

    add_executable(UtilityProfileTest UtilityProfileTest.cpp UtilityProfileFixture.cpp)
    target_link_libraries(UtilityProfileTest PRIVATE NexusUtility)
    nexus_compile_without_exceptions(UtilityProfileTest)
    utility_precise(UtilityProfileTest)
    add_test(NAME UtilityProfileTest COMMAND UtilityProfileTest)

    add_executable(UtilityProfileChoiceTest UtilityProfileChoiceTest.cpp)
    target_link_libraries(UtilityProfileChoiceTest PRIVATE NexusUtility)
    nexus_compile_without_exceptions(UtilityProfileChoiceTest)
    utility_precise(UtilityProfileChoiceTest)
    add_test(NAME UtilityProfileChoiceTest COMMAND UtilityProfileChoiceTest)
endif()
