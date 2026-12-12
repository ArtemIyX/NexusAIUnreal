cmake_minimum_required(VERSION 3.20)
project(NexusSpatial LANGUAGES CXX)

include(CTest)
include(../NexusRuntimeCompile.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(spatial "../../../Source/NexusSpatial" ABSOLUTE)
add_library(NexusSpatial STATIC
    "${spatial}/Private/SpatialCookedQuery.cpp"
    "${spatial}/Private/SpatialCoverGenerator.cpp"
    "${spatial}/Private/SpatialCoverMerge.cpp"
    "${spatial}/Private/SpatialCoverProbes.cpp"
    "${spatial}/Private/SpatialCoverSampling.cpp"
    "${spatial}/Private/SpatialCoverTile.cpp"
    "${spatial}/Private/SpatialCoverWire.cpp"
    "${spatial}/Private/SpatialExposureRaster.cpp"
    "${spatial}/Private/SpatialGridAxis.cpp"
    "${spatial}/Private/SpatialNavSnapshot.cpp"
    "${spatial}/Private/SpatialPathContext.cpp"
    "${spatial}/Private/SpatialProviderRevision.cpp"
    "${spatial}/Private/SpatialQueryCandidates.cpp"
    "${spatial}/Private/SpatialQueryDefinition.cpp"
    "${spatial}/Private/SpatialQueryDiagnostics.cpp"
    "${spatial}/Private/SpatialQueryGeometry.cpp"
    "${spatial}/Private/SpatialQueryJob.cpp"
    "${spatial}/Private/SpatialQueryNavigation.cpp"
    "${spatial}/Private/SpatialQueryOverwatch.cpp"
    "${spatial}/Private/SpatialQueryRanking.cpp"
    "${spatial}/Private/SpatialQueryRayResolve.cpp"
    "${spatial}/Private/SpatialQueryRays.cpp"
    "${spatial}/Private/SpatialQueryService.cpp"
    "${spatial}/Private/SpatialQueryServiceLifetime.cpp"
    "${spatial}/Private/SpatialQueryServiceNavBatch.cpp"
    "${spatial}/Private/SpatialQueryServiceNavigation.cpp"
    "${spatial}/Private/SpatialQueryServicePort.cpp"
    "${spatial}/Private/SpatialQueryServiceRays.cpp"
    "${spatial}/Private/SpatialQueryServiceTick.cpp"
    "${spatial}/Private/SpatialQueryWire.cpp"
    "${spatial}/Private/SpatialReachabilityRequest.cpp"
    "${spatial}/Private/SpatialTerrainAnalysis.cpp"
    "${spatial}/Private/SpatialTerrainDirection.cpp"
    "${spatial}/Private/SpatialTerrainQuantization.cpp"
    "${spatial}/Private/SpatialTerrainTile.cpp"
    "${spatial}/Private/SpatialTerrainWire.cpp")
target_compile_features(NexusSpatial PUBLIC cxx_std_20)
target_compile_definitions(NexusSpatial PUBLIC NEXUSSPATIAL_API=)
target_include_directories(NexusSpatial PUBLIC "${spatial}/Public")
nexus_link_runtime_support(NexusSpatial PUBLIC)
nexus_compile_without_exceptions(NexusSpatial)

add_executable(SpatialProviderContractTest SpatialProviderContractTest.cpp)
target_link_libraries(SpatialProviderContractTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialProviderContractTest)
add_test(NAME SpatialProviderContractTest COMMAND SpatialProviderContractTest)

add_executable(SpatialProviderTest SpatialProviderTest.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp)
target_link_libraries(SpatialProviderTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialProviderTest)
add_test(NAME SpatialProviderTest COMMAND SpatialProviderTest)

set(allocation_probe "${CMAKE_CURRENT_SOURCE_DIR}/../Attention/Fixtures")
add_executable(SpatialCoverTest SpatialCoverTest.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp
    "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialCoverTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialCoverTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialCoverTest)
add_test(NAME SpatialCoverTest COMMAND SpatialCoverTest)

add_executable(SpatialQueryTest SpatialQueryTest.cpp SpatialQueryTestScene.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp
    "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialQueryTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialQueryTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialQueryTest)
add_test(NAME SpatialQueryTest COMMAND SpatialQueryTest)

add_executable(SpatialQueryServiceTest SpatialQueryServiceTest.cpp SpatialQueryServiceBudgetTest.cpp
    SpatialQueryServiceOrderTest.cpp SpatialQueryServicePathTest.cpp SpatialQueryServiceOverwatchTest.cpp
    SpatialOverwatchTestScene.cpp SpatialQueryTestScene.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp
    "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialQueryServiceTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialQueryServiceTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialQueryServiceTest)
add_test(NAME SpatialQueryServiceTest COMMAND SpatialQueryServiceTest)

add_executable(SpatialCookedQueryTest SpatialCookedQueryTest.cpp SpatialQueryTestScene.cpp
    SpatialFakeNav.cpp SpatialFakePhysics.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialCookedQueryTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialCookedQueryTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialCookedQueryTest)
add_test(NAME SpatialCookedQueryTest COMMAND SpatialCookedQueryTest)

add_executable(SpatialTerrainTest SpatialTerrainTest.cpp)
target_link_libraries(SpatialTerrainTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialTerrainTest)
add_test(NAME SpatialTerrainTest COMMAND SpatialTerrainTest)

add_executable(SpatialPathProfileTest SpatialPathProfileTest.cpp)
target_link_libraries(SpatialPathProfileTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialPathProfileTest)
add_test(NAME SpatialPathProfileTest COMMAND SpatialPathProfileTest)

add_executable(SpatialOverwatchTest SpatialOverwatchTest.cpp SpatialOverwatchTestScene.cpp
    SpatialQueryTestScene.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialOverwatchTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialOverwatchTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialOverwatchTest)
add_test(NAME SpatialOverwatchTest COMMAND SpatialOverwatchTest)
