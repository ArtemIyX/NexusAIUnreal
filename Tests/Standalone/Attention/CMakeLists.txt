cmake_minimum_required(VERSION 3.20)
project(NexusAttention LANGUAGES CXX)

include(CTest)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_ATTENTION "${NEXUS_ROOT}/Source/NexusAttention")
include("${CMAKE_CURRENT_LIST_DIR}/NexusAttention.cmake")
nexus_define_attention()

if(BUILD_TESTING)
    add_library(AttentionFixtures STATIC Fixtures/AttentionFixture.cpp)
    target_link_libraries(AttentionFixtures PUBLIC NexusAttention)
    target_include_directories(AttentionFixtures PUBLIC Fixtures)
    attention_precise(AttentionFixtures)
    add_executable(AttentionBenchmark
        AttentionBenchmark.cpp
        Bench/AttentionBenchRunner.cpp
        Bench/AttentionBenchRuntime.cpp
        Bench/AttentionBenchReport.cpp
        Fixtures/AttentionAllocationProbe.cpp)
    target_link_libraries(AttentionBenchmark PRIVATE AttentionFixtures)
    target_include_directories(AttentionBenchmark PRIVATE "${NEXUS_ATTENTION}/Private/Attention")
    attention_precise(AttentionBenchmark)
    foreach(target IN ITEMS AttentionScoreTest AttentionStateTest AttentionDelayTest)
        add_executable(${target} "${target}.cpp")
        target_link_libraries(${target} PRIVATE AttentionFixtures)
        attention_precise(${target})
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    target_include_directories(AttentionDelayTest PRIVATE "${NEXUS_ATTENTION}/Private/Attention")

    find_package(Threads REQUIRED)
    set(NEXUS_HEARING "${NEXUS_ROOT}/Source/NexusHearing")
    file(GLOB NEXUS_HEARING_SOURCES CONFIGURE_DEPENDS
        "${NEXUS_HEARING}/Private/Hearing/Propagation/*.cpp"
        "${NEXUS_HEARING}/Private/Hearing/Reception/*.cpp")
    add_library(AttentionFixtureHearing STATIC ${NEXUS_HEARING_SOURCES})
    target_compile_features(AttentionFixtureHearing PUBLIC cxx_std_20)
    target_include_directories(AttentionFixtureHearing PUBLIC "${NEXUS_HEARING}/Public")
    nexus_link_runtime_support(AttentionFixtureHearing PUBLIC)
    attention_precise(AttentionFixtureHearing)
    nexus_compile_without_exceptions(AttentionFixtureHearing)
    add_executable(AttentionHearingIntegrationTest
        AttentionHearingIntegrationTest.cpp
        Fixtures/AttentionHearingAdapter.cpp
        Fixtures/AttentionHearingHistory.cpp
        Fixtures/AttentionHearingHistoryTiming.cpp)
    target_link_libraries(AttentionHearingIntegrationTest PRIVATE AttentionFixtures AttentionFixtureHearing Threads::Threads)
    attention_precise(AttentionHearingIntegrationTest)
    add_test(NAME AttentionHearingIntegrationTest COMMAND AttentionHearingIntegrationTest)
    add_executable(AttentionAllocationTest AttentionAllocationTest.cpp Fixtures/AttentionAllocationProbe.cpp)
    target_link_libraries(AttentionAllocationTest PRIVATE AttentionFixtures)
    attention_precise(AttentionAllocationTest)
    add_test(NAME AttentionAllocationTest COMMAND AttentionAllocationTest)
    add_executable(AttentionRuntimeSeamsTest AttentionRuntimeSeamsTest.cpp ../AITransport/TransportAllocationProbe.cpp)
    target_link_libraries(AttentionRuntimeSeamsTest PRIVATE AttentionFixtures Threads::Threads)
    attention_precise(AttentionRuntimeSeamsTest)
    nexus_compile_without_exceptions(AttentionRuntimeSeamsTest)
    add_test(NAME AttentionRuntimeSeamsTest COMMAND AttentionRuntimeSeamsTest)
    add_executable(AttentionProfileLeaseTest AttentionProfileLeaseTest.cpp ../AITransport/TransportAllocationProbe.cpp)
    target_link_libraries(AttentionProfileLeaseTest PRIVATE AttentionFixtures Threads::Threads)
    attention_precise(AttentionProfileLeaseTest)
    nexus_compile_without_exceptions(AttentionProfileLeaseTest)
    add_test(NAME AttentionProfileLeaseTest COMMAND AttentionProfileLeaseTest)
    add_test(NAME AttentionTruthIsolation
        COMMAND "${CMAKE_COMMAND}" "-DNEXUS_ROOT=${NEXUS_ROOT}" -P "${CMAKE_CURRENT_LIST_DIR}/CheckAttentionIsolation.cmake")
endif()
