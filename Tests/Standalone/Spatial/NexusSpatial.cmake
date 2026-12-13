include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")

function(nexus_define_spatial)
    if(TARGET NexusSpatial)
        return()
    endif()
get_filename_component(spatial "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../../Source/NexusSpatial" ABSOLUTE)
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
    "${spatial}/Private/SpatialNavSourceCodec.cpp"
    "${spatial}/Private/SpatialExposureCodec.cpp"
    "${spatial}/Private/SpatialQueryDefinitionCodec.cpp"
    "${spatial}/Private/SpatialOverwatchDefinitionCodec.cpp"
    "${spatial}/Private/SpatialQueryWork.cpp"
    "${spatial}/Private/SpatialQueryWorkState.cpp"
    "${spatial}/Private/SpatialQueryWorkDispatch.cpp"
    "${spatial}/Private/SpatialQueryDiagnosticsPublicationPool.cpp"
    "${spatial}/Private/SpatialCoverPublicationPool.cpp"
    "${spatial}/Private/SpatialCoverWork.cpp"
    "${spatial}/Private/SpatialTerrainPublicationPool.cpp"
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
endfunction()

function(nexus_link_spatial Target Visibility)
    nexus_define_spatial()
    target_link_libraries(${Target} ${Visibility} NexusSpatial)
endfunction()
