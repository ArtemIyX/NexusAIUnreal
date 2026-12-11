cmake_minimum_required(VERSION 3.20)
project(NexusStimulusBusStandalone LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)
set(CMAKE_CXX_EXTENSIONS OFF)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_MODULE "${NEXUS_ROOT}/Source/NexusStimulusBus")
file(GLOB_RECURSE NEXUS_SOURCES CONFIGURE_DEPENDS "${NEXUS_MODULE}/Private/StimulusBus/*.cpp")

add_library(NexusStimulusBus STATIC ${NEXUS_SOURCES})
nexus_compile_without_exceptions(NexusStimulusBus)
nexus_link_runtime_support(NexusStimulusBus PUBLIC)
target_compile_features(NexusStimulusBus PUBLIC cxx_std_20)
target_include_directories(NexusStimulusBus
    PUBLIC "${NEXUS_MODULE}/Public"
    PRIVATE "${NEXUS_MODULE}/Private")
target_link_libraries(NexusStimulusBus PRIVATE Threads::Threads)

function(add_stimulus_executable target)
    add_executable(${target} "../${target}.cpp")
    target_include_directories(${target} PRIVATE "${NEXUS_MODULE}/Private")
    target_link_libraries(${target} PRIVATE NexusStimulusBus Threads::Threads)
endfunction()

add_stimulus_executable(StimulusBusBenchmark)
if(BUILD_TESTING)
    foreach(target IN ITEMS StimulusBusReferenceTest StimulusBusTransportTest StimulusBusLifecycleTest
            StimulusBusConcurrentTest StimulusBusAllocationTest)
        add_stimulus_executable(${target})
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
    add_test(NAME StimulusBusTruthIsolation
        COMMAND "${CMAKE_COMMAND}" "-DNEXUS_ROOT=${NEXUS_ROOT}" -P "${CMAKE_CURRENT_LIST_DIR}/CheckTruthIsolation.cmake")
endif()
