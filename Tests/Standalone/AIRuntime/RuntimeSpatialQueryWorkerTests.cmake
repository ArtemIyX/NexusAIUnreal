add_executable(RuntimeSpatialQueryWorkerTest RuntimeSpatialQueryWorkerTest.cpp
    ../Spatial/SpatialFakeNav.cpp ../Spatial/SpatialFakePhysics.cpp)
target_link_libraries(RuntimeSpatialQueryWorkerTest PRIVATE NexusAIRuntime Threads::Threads)
nexus_compile_without_exceptions(RuntimeSpatialQueryWorkerTest)
foreach(query_worker_case pipeline silent overwatch cleanup)
    add_test(NAME RuntimeSpatialQueryWorker_${query_worker_case} COMMAND RuntimeSpatialQueryWorkerTest ${query_worker_case})
    set_tests_properties(RuntimeSpatialQueryWorker_${query_worker_case} PROPERTIES TIMEOUT 30)
endforeach()
