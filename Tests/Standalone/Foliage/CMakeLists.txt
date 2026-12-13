cmake_minimum_required(VERSION 3.20)
project(NexusFoliage LANGUAGES CXX)

include(CTest)
include("../NexusRuntimeCompile.cmake")
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(NEXUS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEXUS_FOLIAGE "${NEXUS_ROOT}/Source/NexusFoliage")
set(FOLIAGE_PRIVATE "${NEXUS_FOLIAGE}/Private/Foliage")

function(foliage_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict /W4)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic)
    endif()
endfunction()

set(FOLIAGE_SOURCES
    Bake/FoliageBaker.cpp
    Bake/FoliageFitSolver.cpp
    Cooked/FoliageCook.cpp
    Cooked/FoliageCookCodec.cpp
    Cooked/FoliageCookRecords.cpp
    Geometry/FoliageChordPacket.cpp
    Geometry/FoliageFusedMath.cpp
    Geometry/FoliageGeometry.cpp
    Geometry/FoliageIntersections.cpp
    Grid/FoliageDirectCells.cpp
    Grid/FoliageGridBuild.cpp
    Grid/FoliageGridIndex.cpp
    Grid/FoliageGridReferences.cpp
    Grid/FoliageSnapshot.cpp
    March/FoliageCellMarch.cpp
    March/FoliageDda.cpp
    March/FoliageFieldMarch.cpp
    March/FoliageGridMarcher.cpp
    Providers/GridTransmittancePort.cpp
    Providers/GridTransmittanceState.cpp)
list(TRANSFORM FOLIAGE_SOURCES PREPEND "${FOLIAGE_PRIVATE}/")
add_library(NexusFoliage STATIC ${FOLIAGE_SOURCES})
target_compile_features(NexusFoliage PUBLIC cxx_std_20)
target_compile_definitions(NexusFoliage PUBLIC NEXUSFOLIAGE_STATIC=1)
target_include_directories(NexusFoliage PUBLIC "${NEXUS_FOLIAGE}/Public" PRIVATE "${FOLIAGE_PRIVATE}")
nexus_link_runtime_support(NexusFoliage PUBLIC)
foliage_precise(NexusFoliage)
nexus_compile_without_exceptions(NexusFoliage)

if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_subdirectory("../Vision" "${CMAKE_CURRENT_BINARY_DIR}/vision")
    set(FOLIAGE_ALLOCATION_PROBE "${CMAKE_CURRENT_LIST_DIR}/../Attention/Fixtures")
    add_executable(FoliageCoreTest FoliageCoreTest.cpp "${FOLIAGE_ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(FoliageCoreTest PRIVATE "${FOLIAGE_ALLOCATION_PROBE}" Fixtures)
    target_link_libraries(FoliageCoreTest PRIVATE NexusFoliage)
    foliage_precise(FoliageCoreTest)
    add_test(NAME FoliageCoreTest COMMAND FoliageCoreTest)

    add_executable(FoliageAllocationFailureTest FoliageAllocationFailureTest.cpp)
    target_include_directories(FoliageAllocationFailureTest PRIVATE Fixtures)
    target_link_libraries(FoliageAllocationFailureTest PRIVATE NexusFoliage)
    foliage_precise(FoliageAllocationFailureTest)
    nexus_compile_without_exceptions(FoliageAllocationFailureTest)
    add_test(NAME FoliageAllocationFailureTest COMMAND FoliageAllocationFailureTest)

    add_executable(FoliagePacketTest FoliagePacketTest.cpp)
    target_link_libraries(FoliagePacketTest PRIVATE NexusFoliage)
    foliage_precise(FoliagePacketTest)
    add_test(NAME FoliagePacketTest COMMAND FoliagePacketTest)

    add_executable(FoliageProviderTest FoliageProviderTest.cpp "${FOLIAGE_ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(FoliageProviderTest PRIVATE "${FOLIAGE_ALLOCATION_PROBE}")
    target_link_libraries(FoliageProviderTest PRIVATE NexusFoliage)
    foliage_precise(FoliageProviderTest)
    add_test(NAME FoliageProviderTest COMMAND FoliageProviderTest)

    set(VISION_FIXTURES "${CMAKE_CURRENT_LIST_DIR}/../Vision/Fixtures")
    add_library(FoliageVisionFixtures STATIC "${VISION_FIXTURES}/ScriptedVisionRayPort.cpp"
        "${VISION_FIXTURES}/VisionScene.cpp" "${VISION_FIXTURES}/VisionFixture.cpp")
    target_include_directories(FoliageVisionFixtures PUBLIC "${VISION_FIXTURES}")
    target_link_libraries(FoliageVisionFixtures PUBLIC NexusVision)
    foliage_precise(FoliageVisionFixtures)

    add_executable(FoliageVisionTest FoliageVisionTest.cpp "${FOLIAGE_ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(FoliageVisionTest PRIVATE "${FOLIAGE_ALLOCATION_PROBE}" Fixtures)
    target_link_libraries(FoliageVisionTest PRIVATE FoliageVisionFixtures NexusFoliage)
    foliage_precise(FoliageVisionTest)
    add_test(NAME FoliageVisionTest COMMAND FoliageVisionTest)

    add_executable(FoliagePreparationTest FoliagePreparationTest.cpp)
    target_link_libraries(FoliagePreparationTest PRIVATE NexusFoliage)
    foliage_precise(FoliagePreparationTest)
    nexus_compile_without_exceptions(FoliagePreparationTest)
    add_test(NAME FoliagePreparationTest COMMAND FoliagePreparationTest)

    add_executable(FoliageBenchmark FoliageBenchmark.cpp "${FOLIAGE_ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(FoliageBenchmark PRIVATE "${FOLIAGE_ALLOCATION_PROBE}" Fixtures)
    target_link_libraries(FoliageBenchmark PRIVATE FoliageVisionFixtures NexusFoliage)
    foliage_precise(FoliageBenchmark)
endif()
