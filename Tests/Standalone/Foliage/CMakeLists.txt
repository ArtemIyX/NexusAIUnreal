cmake_minimum_required(VERSION 3.20)
project(NexusFoliage LANGUAGES CXX)

include(CTest)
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
    Geometry/FoliageGeometry.cpp
    Geometry/FoliageIntersections.cpp
    Grid/FoliageGridBuild.cpp
    Grid/FoliageGridIndex.cpp
    Grid/FoliageGridReferences.cpp
    Grid/FoliageSnapshot.cpp
    March/FoliageCellMarch.cpp
    March/FoliageDda.cpp
    March/FoliageFieldMarch.cpp
    March/FoliageGridMarcher.cpp)
list(TRANSFORM FOLIAGE_SOURCES PREPEND "${FOLIAGE_PRIVATE}/")
add_library(NexusFoliage STATIC ${FOLIAGE_SOURCES})
target_compile_features(NexusFoliage PUBLIC cxx_std_20)
target_compile_definitions(NexusFoliage PUBLIC NEXUSFOLIAGE_STATIC=1)
target_include_directories(NexusFoliage PUBLIC "${NEXUS_FOLIAGE}/Public" PRIVATE "${FOLIAGE_PRIVATE}")
foliage_precise(NexusFoliage)

if(BUILD_TESTING)
    set(FOLIAGE_ALLOCATION_PROBE "${CMAKE_CURRENT_LIST_DIR}/../Attention/Fixtures")
    add_executable(FoliageCoreTest FoliageCoreTest.cpp "${FOLIAGE_ALLOCATION_PROBE}/AttentionAllocationProbe.cpp")
    target_include_directories(FoliageCoreTest PRIVATE "${FOLIAGE_ALLOCATION_PROBE}" Fixtures)
    target_link_libraries(FoliageCoreTest PRIVATE NexusFoliage)
    foliage_precise(FoliageCoreTest)
    add_test(NAME FoliageCoreTest COMMAND FoliageCoreTest)
endif()
