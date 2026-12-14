cmake_minimum_required(VERSION 3.20)
project(NexusSpatial LANGUAGES CXX)

include(CTest)
include(../NexusRuntimeCompile.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

include(NexusSpatial.cmake)
nexus_define_spatial()

find_package(Threads REQUIRED)
set(allocation_probe "${CMAKE_CURRENT_SOURCE_DIR}/../Attention/Fixtures")
add_executable(SpatialTileArtifactCodecTest SpatialTileArtifactCodecTest.cpp SpatialQueryTestScene.cpp
    SpatialFakeNav.cpp SpatialFakePhysics.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialTileArtifactCodecTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialTileArtifactCodecTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialTileArtifactCodecTest)
foreach(case IN ITEMS cover terrain malformed preservation allocations)
    add_test(NAME SpatialTileArtifactCodec_${case} COMMAND SpatialTileArtifactCodecTest ${case})
    set_tests_properties(SpatialTileArtifactCodec_${case} PROPERTIES TIMEOUT 30)
endforeach()

add_executable(SpatialQueryWorkTest SpatialQueryWorkTest.cpp SpatialQueryTestScene.cpp SpatialOverwatchTestScene.cpp
    SpatialFakeNav.cpp SpatialFakePhysics.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialQueryWorkTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialQueryWorkTest PRIVATE NexusSpatial Threads::Threads)
nexus_compile_without_exceptions(SpatialQueryWorkTest)
foreach(case IN ITEMS preparation parity overwatch_acceptance overwatch_codec firing identity readiness origin groups expiry cancellation pressure validation allocations codec)
    add_test(NAME SpatialQueryWork_${case} COMMAND SpatialQueryWorkTest ${case})
endforeach()

add_executable(SpatialQueryDiagnosticsPoolTest SpatialQueryDiagnosticsPoolTest.cpp SpatialQueryTestScene.cpp
    SpatialFakeNav.cpp SpatialFakePhysics.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialQueryDiagnosticsPoolTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialQueryDiagnosticsPoolTest PRIVATE NexusSpatial Threads::Threads)
nexus_compile_without_exceptions(SpatialQueryDiagnosticsPoolTest)
foreach(case IN ITEMS preparation capacity reset lifetime allocations)
    add_test(NAME SpatialQueryDiagnosticsPool_${case} COMMAND SpatialQueryDiagnosticsPoolTest ${case})
endforeach()

add_executable(SpatialCoverWorkTest SpatialCoverWorkTest.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp)
target_link_libraries(SpatialCoverWorkTest PRIVATE NexusSpatial Threads::Threads)
nexus_compile_without_exceptions(SpatialCoverWorkTest)
foreach(case IN ITEMS preparation parity projection pool tokens lifetime allocations)
    add_test(NAME SpatialCoverWork_${case} COMMAND SpatialCoverWorkTest ${case})
endforeach()

add_executable(SpatialTerrainPoolTest SpatialTerrainPoolTest.cpp "${allocation_probe}/AttentionAllocationProbe.cpp")
target_include_directories(SpatialTerrainPoolTest PRIVATE "${allocation_probe}")
target_link_libraries(SpatialTerrainPoolTest PRIVATE NexusSpatial Threads::Threads)
nexus_compile_without_exceptions(SpatialTerrainPoolTest)
foreach(case IN ITEMS preparation parity reuse capacity lifetime allocations)
    add_test(NAME SpatialTerrainPool_${case} COMMAND SpatialTerrainPoolTest ${case})
endforeach()

add_executable(SpatialProviderContractTest SpatialProviderContractTest.cpp)
target_link_libraries(SpatialProviderContractTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialProviderContractTest)
add_test(NAME SpatialProviderContractTest COMMAND SpatialProviderContractTest)

add_executable(SpatialProviderTest SpatialProviderTest.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp)
target_link_libraries(SpatialProviderTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialProviderTest)
add_test(NAME SpatialProviderTest COMMAND SpatialProviderTest)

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
