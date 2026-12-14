include("${CMAKE_CURRENT_LIST_DIR}/../NexusRuntimeCompile.cmake")

function(nexus_link_ai_transport target visibility)
    if(NOT TARGET NexusAITransport)
        get_filename_component(transport "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../../Source/NexusAITransport" ABSOLUTE)
        add_library(NexusAITransport STATIC "${transport}/Private/EndpointRegistry.cpp"
            "${transport}/Private/SnapshotStore.cpp" "${transport}/Private/SnapshotLease.cpp"
            "${transport}/Private/RequestPorts.cpp" "${transport}/Private/RequestLedger.cpp"
            "${transport}/Private/OwnedMessageLane.cpp")
        target_compile_features(NexusAITransport PUBLIC cxx_std_20)
        target_include_directories(NexusAITransport PUBLIC "${transport}/Public")
        target_compile_definitions(NexusAITransport PUBLIC NEXUSAITRANSPORT_API=)
        nexus_link_runtime_support(NexusAITransport PUBLIC)
        nexus_compile_without_exceptions(NexusAITransport)
        if(BUILD_TESTING)
            target_compile_definitions(NexusAITransport PRIVATE NEXUS_TRANSPORT_TEST_SEAMS=1)
        endif()
    endif()
    target_link_libraries(${target} ${visibility} NexusAITransport)
endfunction()
