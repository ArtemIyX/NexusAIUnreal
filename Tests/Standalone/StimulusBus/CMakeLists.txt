cmake_minimum_required(VERSION 3.20)
project(NexusStimulusBusStandalone LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)
set(CMAKE_CXX_EXTENSIONS OFF)
include("${CMAKE_CURRENT_LIST_DIR}/NexusStimulusBus.cmake")

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_MODULE "${NEXUS_ROOT}/Source/NexusStimulusBus")

function(add_stimulus_executable target)
    add_executable(${target} "../${target}.cpp")
    target_include_directories(${target} PRIVATE "${NEXUS_MODULE}/Private")
    nexus_link_stimulus_bus(${target} PRIVATE)
    target_link_libraries(${target} PRIVATE Threads::Threads)
endfunction()

add_stimulus_executable(StimulusBusBenchmark)
if(BUILD_TESTING)
    add_executable(StimulusPreparationTest StimulusPreparationTest.cpp ../AITransport/TransportAllocationProbe.cpp)
    nexus_link_stimulus_bus(StimulusPreparationTest PRIVATE)
    nexus_compile_without_exceptions(StimulusPreparationTest)
    add_test(NAME StimulusPreparationTest COMMAND StimulusPreparationTest)
    foreach(target IN ITEMS StimulusBusReferenceTest StimulusBusTransportTest StimulusBusLifecycleTest
            StimulusBusConcurrentTest StimulusBusAllocationTest)
        add_stimulus_executable(${target})
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    add_test(NAME StimulusBusTruthIsolation
        COMMAND "${CMAKE_COMMAND}" "-DNEXUS_ROOT=${NEXUS_ROOT}" -P "${CMAKE_CURRENT_LIST_DIR}/CheckTruthIsolation.cmake")
endif()
