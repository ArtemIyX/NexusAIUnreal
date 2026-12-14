include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/NexusRuntimeCompile.cmake")

function(foliage_precise target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:strict /W4)
    else()
        target_compile_options(${target} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic)
    endif()
endfunction()

function(nexus_define_foliage)
    if(TARGET NexusFoliage)
        return()
    endif()
    get_filename_component(NEXUS_FOLIAGE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Source/NexusFoliage" ABSOLUTE)
    set(FOLIAGE_PRIVATE "${NEXUS_FOLIAGE}/Private/Foliage")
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
endfunction()
