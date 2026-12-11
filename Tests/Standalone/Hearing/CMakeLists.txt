cmake_minimum_required(VERSION 3.20)
project(NexusHearingStandalone LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)
set(CMAKE_CXX_EXTENSIONS OFF)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_HEARING "${NEXUS_ROOT}/Source/NexusHearing")
file(GLOB NEXUS_HEARING_SOURCES CONFIGURE_DEPENDS "${NEXUS_HEARING}/Private/Hearing/Propagation/*.cpp")
list(APPEND NEXUS_HEARING_SOURCES
    "${NEXUS_HEARING}/Private/Hearing/Localization/HearingLocalization.cpp"
    "${NEXUS_HEARING}/Private/Hearing/Reception/HearingReception.cpp")

add_library(NexusHearing STATIC ${NEXUS_HEARING_SOURCES})
nexus_compile_without_exceptions(NexusHearing)
target_compile_features(NexusHearing PUBLIC cxx_std_20)
target_include_directories(NexusHearing PUBLIC "${NEXUS_HEARING}/Public")
nexus_link_runtime_support(NexusHearing PUBLIC)
function(hearing_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off)
    endif()
endfunction()
hearing_precise(NexusHearing)

set(NEXUS_BUS "${NEXUS_ROOT}/Source/NexusStimulusBus")
file(GLOB_RECURSE NEXUS_BUS_SOURCES CONFIGURE_DEPENDS "${NEXUS_BUS}/Private/StimulusBus/*.cpp")
add_library(HearingFixtureBus STATIC ${NEXUS_BUS_SOURCES})
nexus_compile_without_exceptions(HearingFixtureBus)
target_compile_features(HearingFixtureBus PUBLIC cxx_std_20)
target_include_directories(HearingFixtureBus PUBLIC "${NEXUS_BUS}/Public" PRIVATE "${NEXUS_BUS}/Private")
nexus_link_runtime_support(HearingFixtureBus PUBLIC)

file(GLOB HEARING_FIXTURES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/Fixtures/*.cpp")
add_library(HearingFixtures STATIC ${HEARING_FIXTURES})
target_link_libraries(HearingFixtures PUBLIC NexusHearing PRIVATE HearingFixtureBus)
target_include_directories(HearingFixtures PUBLIC Fixtures)
hearing_precise(HearingFixtures)

add_executable(HearingBenchmark
    HearingBenchmark.cpp HearingBenchmarkClock.cpp HearingBenchmarkHistory.cpp
    HearingBenchmarkReception.cpp HearingBenchmarkReceptionCounts.cpp HearingBenchmarkReport.cpp
    HearingBenchmarkVariant.cpp HearingBenchmarkVariantReception.cpp)
target_link_libraries(HearingBenchmark PRIVATE HearingFixtures)
hearing_precise(HearingBenchmark)

if(BUILD_TESTING)
    foreach(target IN ITEMS HearingKernelTest HearingReceptionTest HearingRangeBatchTest HearingAllocationTest
        HearingLocalizationTest)
        add_executable(${target} "${target}.cpp")
        target_link_libraries(${target} PRIVATE NexusHearing)
        add_test(NAME ${target} COMMAND ${target})
        hearing_precise(${target})
    endforeach()
    foreach(target IN ITEMS HearingTerrainTest HearingIntegrationTest)
        add_executable(${target} "${target}.cpp")
        target_link_libraries(${target} PRIVATE HearingFixtures HearingFixtureBus Threads::Threads)
        hearing_precise(${target})
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    add_test(NAME HearingTruthIsolation
        COMMAND "${CMAKE_COMMAND}" "-DNEXUS_ROOT=${NEXUS_ROOT}" -P "${CMAKE_CURRENT_LIST_DIR}/CheckTruthIsolation.cmake")
endif()
