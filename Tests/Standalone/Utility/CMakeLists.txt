cmake_minimum_required(VERSION 3.20)
project(NexusUtilityStandalone LANGUAGES CXX)

include(CTest)
include(NexusUtility.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)
nexus_define_utility()

if(BUILD_TESTING)
    add_executable(UtilityAgentKernelTest UtilityAgentKernelTest.cpp UtilityProfileFixture.cpp)
    target_link_libraries(UtilityAgentKernelTest PRIVATE NexusUtility)
    nexus_compile_without_exceptions(UtilityAgentKernelTest)
    utility_precise(UtilityAgentKernelTest)
    foreach(case IN ITEMS preparation revisions targets history cooldowns rollback allocations)
        add_test(NAME UtilityAgentKernel_${case} COMMAND UtilityAgentKernelTest ${case})
    endforeach()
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
