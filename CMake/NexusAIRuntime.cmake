include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/NexusRuntimeCompile.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Scheduler/NexusScheduler.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/AITransport/NexusAITransport.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Utility/NexusUtility.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Hfsm/NexusHfsm.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Reservations/NexusReservations.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Goap/NexusGoap.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Htn/NexusHtn.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Spatial/NexusSpatial.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/StimulusBus/NexusStimulusBus.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Hearing/NexusHearing.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/NexusFoliage.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Vision/NexusVision.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../Tests/Standalone/Attention/NexusAttention.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/NexusBeliefs.cmake")

# Defines one portable library; callers retain their own project and testing policy.
function(nexus_add_airuntime)
    # Threads imported targets are directory-scoped, even when the library already exists.
    find_package(Threads REQUIRED)
    if(TARGET NexusAIRuntime)
        if(NOT TARGET Nexus::AIRuntime)
            add_library(Nexus::AIRuntime ALIAS NexusAIRuntime)
        endif()
        return()
    endif()

    set(CMAKE_CXX_EXTENSIONS OFF)
    get_filename_component(runtime "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../Source/NexusAIRuntime" ABSOLUTE)
    nexus_define_foliage()
    nexus_define_beliefs()
    add_library(NexusAIRuntime STATIC "${runtime}/Private/RuntimeInstance.cpp" "${runtime}/Private/RuntimeClock.cpp"
        "${runtime}/Private/RuntimeStagePrepare.cpp" "${runtime}/Private/RuntimeStages.cpp"
        "${runtime}/Private/RuntimeAdmission.cpp" "${runtime}/Private/RuntimeReplay.cpp"
        "${runtime}/Private/RuntimeReplayValidation.cpp" "${runtime}/Private/RuntimeReplayPrepare.cpp"
        "${runtime}/Private/RuntimeReplayCommit.cpp" "${runtime}/Private/RuntimeReplaySpatial.cpp"
        "${runtime}/Private/RuntimeReplayPerception.cpp"
        "${runtime}/Private/RuntimeExecutionSession.cpp" "${runtime}/Private/RuntimeHostLoop.cpp"
        "${runtime}/Private/RuntimeWorker.cpp" "${runtime}/Private/RuntimeShutdown.cpp"
        "${runtime}/Private/RuntimeAgents.cpp" "${runtime}/Private/RuntimeUtility.cpp"
        "${runtime}/Private/RuntimeUtilityProtocol.cpp" "${runtime}/Private/RuntimeUtilityCatalogState.cpp"
        "${runtime}/Private/RuntimeSpatial.cpp" "${runtime}/Private/RuntimeSpatialProtocol.cpp"
        "${runtime}/Private/RuntimeSpatialProviderCodec.cpp" "${runtime}/Private/RuntimeSpatialProviders.cpp"
        "${runtime}/Private/RuntimeSpatialCommands.cpp" "${runtime}/Private/RuntimeSpatialInstance.cpp"
        "${runtime}/Private/RuntimeSpatialReplay.cpp" "${runtime}/Private/RuntimeSpatialSourceCatalogState.cpp"
        "${runtime}/Private/RuntimeSpatialQueryProtocol.cpp" "${runtime}/Private/RuntimeSpatialQueryProviderCodec.cpp"
        "${runtime}/Private/RuntimeSpatialQueryProviders.cpp" "${runtime}/Private/RuntimeSpatialQueryCommands.cpp"
        "${runtime}/Private/RuntimeSpatialQueryState.cpp" "${runtime}/Private/RuntimeSpatialQueryInstance.cpp"
        "${runtime}/Private/RuntimeSpatialQueryArtifact.cpp" "${runtime}/Private/RuntimeSpatialExposureCatalogState.cpp"
        "${runtime}/Private/RuntimeUtilityCommands.cpp" "${runtime}/Private/RuntimeUtilityCapture.cpp" "${runtime}/Private/RuntimeUtilityMappings.cpp"
        "${runtime}/Private/UtilityClientSession.cpp" "${runtime}/Private/UtilityClientCommands.cpp"
        "${runtime}/Private/UtilityClientReplies.cpp" "${runtime}/Private/UtilityClientCapture.cpp"
        "${runtime}/Private/RuntimeProviderData.cpp" "${runtime}/Private/RuntimeProviders.cpp"
        "${runtime}/Private/SpatialClientSession.cpp" "${runtime}/Private/SpatialClientCommands.cpp"
        "${runtime}/Private/SpatialClientReplies.cpp" "${runtime}/Private/SpatialClientReadback.cpp"
        "${runtime}/Private/SpatialClientArtifact.cpp"
        "${runtime}/Private/RuntimeSimulationTime.cpp" "${runtime}/Private/RuntimePerceptionStages.cpp"
        "${runtime}/Private/RuntimePerceptionReplay.cpp" "${runtime}/Private/RuntimePerceptionActions.cpp"
        "${runtime}/Private/RuntimeConditionBundleCatalogState.cpp" "${runtime}/Private/RuntimeBlackboardBindings.cpp"
        "${runtime}/Private/RuntimeBlackboardProjectionState.cpp" "${runtime}/Private/RuntimePerceptionConditions.cpp"
        "${runtime}/Private/RuntimeBlackboardState.cpp" "${runtime}/Private/RuntimeBlackboardCommands.cpp"
        "${runtime}/Private/RuntimeBlackboardExecution.cpp" "${runtime}/Private/RuntimeBlackboardProtocol.cpp" "${runtime}/Private/RuntimeBlackboardFrameCodec.cpp"
        "${runtime}/Private/RuntimeBlackboardGuardAccess.cpp" "${runtime}/Private/RuntimeBlackboardFactAccess.cpp"
        "${runtime}/Private/RuntimePerceptionPlanning.cpp"
        "${runtime}/Private/RuntimePlanningState.cpp" "${runtime}/Private/RuntimePlanningCommands.cpp"
        "${runtime}/Private/RuntimePlanningExecution.cpp" "${runtime}/Private/RuntimePlanningProgram.cpp"
        "${runtime}/Private/RuntimePlanningProgramCodec.cpp" "${runtime}/Private/RuntimePlanningProgramCatalogState.cpp"
        "${runtime}/Private/RuntimePlanningProtocol.cpp" "${runtime}/Private/RuntimePlanningFrameCodec.cpp"
        "${runtime}/Private/RuntimeActionsProtocol.cpp" "${runtime}/Private/RuntimeActionsFrameCodec.cpp"
        "${runtime}/Private/RuntimeActionsState.cpp" "${runtime}/Private/RuntimeActionsIntentions.cpp"
        "${runtime}/Private/RuntimeActionsExecution.cpp" "${runtime}/Private/RuntimeActionsCommands.cpp"
        "${runtime}/Private/RuntimeReservationResources.cpp" "${runtime}/Private/RuntimeHfsmProgramCatalogState.cpp"
        "${runtime}/Private/RuntimeHfsmProgram.cpp" "${runtime}/Private/RuntimeHfsmProgramCodec.cpp"
        "${runtime}/Private/RuntimeStimulusProtocol.cpp" "${runtime}/Private/RuntimeStimulusFrameCodec.cpp"
        "${runtime}/Private/RuntimeStimulusState.cpp" "${runtime}/Private/RuntimeStimulusAdmission.cpp" "${runtime}/Private/RuntimeStimulusAmbient.cpp"
        "${runtime}/Private/RuntimeHearingState.cpp" "${runtime}/Private/RuntimeHearingProtocol.cpp" "${runtime}/Private/RuntimeHearingExecution.cpp"
        "${runtime}/Private/RuntimeFoliageCodec.cpp" "${runtime}/Private/RuntimeFoliageCatalogState.cpp"
        "${runtime}/Private/RuntimeVisionProtocol.cpp" "${runtime}/Private/RuntimeVisionFrameCodec.cpp" "${runtime}/Private/RuntimeVisionProviderCodec.cpp"
        "${runtime}/Private/RuntimeVisionState.cpp" "${runtime}/Private/RuntimeVisionProviders.cpp"
        "${runtime}/Private/RuntimeVisionPorts.cpp" "${runtime}/Private/RuntimeVisionExecution.cpp"
        "${runtime}/Private/RuntimePerceptionFoliage.cpp" "${runtime}/Private/RuntimePerceptionVision.cpp"
        "${runtime}/Private/RuntimeBeliefNavigationCatalogState.cpp" "${runtime}/Private/RuntimePerceptionNavigation.cpp"
        "${runtime}/Private/RuntimeAttentionProtocol.cpp" "${runtime}/Private/RuntimeBeliefsProtocol.cpp"
        "${runtime}/Private/RuntimeCognitionState.cpp" "${runtime}/Private/RuntimeCognitionCommands.cpp"
        "${runtime}/Private/RuntimeCognitionLifecycle.cpp" "${runtime}/Private/RuntimeAttentionExecution.cpp" "${runtime}/Private/RuntimeBeliefsExecution.cpp")
    if(WIN32)
        target_sources(NexusAIRuntime PRIVATE "${runtime}/Private/RuntimeWorkerPlatformWindows.cpp")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(NexusAIRuntime PRIVATE "${runtime}/Private/RuntimeWorkerPlatformPosix.cpp")
    else()
        target_sources(NexusAIRuntime PRIVATE "${runtime}/Private/RuntimeWorkerPlatformUnsupported.cpp")
    endif()
    target_link_libraries(NexusAIRuntime PRIVATE Threads::Threads)
    nexus_link_scheduler(NexusAIRuntime PRIVATE)
    nexus_link_ai_transport(NexusAIRuntime PUBLIC)
    nexus_link_utility(NexusAIRuntime PUBLIC)
    nexus_link_hfsm(NexusAIRuntime PUBLIC)
    nexus_link_reservations(NexusAIRuntime PUBLIC)
    nexus_link_goap(NexusAIRuntime PUBLIC)
    nexus_link_htn(NexusAIRuntime PUBLIC)
    nexus_link_spatial(NexusAIRuntime PUBLIC)
    nexus_link_stimulus_bus(NexusAIRuntime PUBLIC)
    nexus_link_hearing(NexusAIRuntime PUBLIC)
    target_link_libraries(NexusAIRuntime PUBLIC NexusFoliage)
    nexus_link_vision(NexusAIRuntime PUBLIC)
    nexus_link_attention(NexusAIRuntime PUBLIC)
    target_link_libraries(NexusAIRuntime PUBLIC NexusBeliefs NexusBlackboard NexusConditionVM)
    target_compile_features(NexusAIRuntime PUBLIC cxx_std_20)
    target_include_directories(NexusAIRuntime PUBLIC "${runtime}/Public")
    nexus_link_runtime_support(NexusAIRuntime PUBLIC)
    nexus_compile_without_exceptions(NexusAIRuntime)
    if(MSVC)
        target_compile_options(NexusAIRuntime PRIVATE /fp:strict)
    else()
        target_compile_options(NexusAIRuntime PRIVATE -fno-fast-math -ffp-contract=off)
    endif()
    target_compile_definitions(NexusRuntimeSupport PUBLIC NEXUS_RUNTIME_SUPPORT_UNREAL=0)
    target_compile_definitions(NexusAIRuntime PUBLIC NEXUSAIRUNTIME_API= NEXUS_RUNTIME_SUPPORT_UNREAL=0)
    add_library(Nexus::AIRuntime ALIAS NexusAIRuntime)
endfunction()
