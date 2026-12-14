add_executable(RuntimeSpatialAdmissionTest RuntimeSpatialAdmissionTest.cpp
    ../Spatial/SpatialFakeNav.cpp ../Spatial/SpatialFakePhysics.cpp)
target_link_libraries(RuntimeSpatialAdmissionTest PRIVATE NexusAIRuntime Threads::Threads)
nexus_compile_without_exceptions(RuntimeSpatialAdmissionTest)
foreach(spatial_admission_case pipeline credits preflight)
    add_test(NAME RuntimeSpatialAdmission_${spatial_admission_case} COMMAND RuntimeSpatialAdmissionTest ${spatial_admission_case})
    set_tests_properties(RuntimeSpatialAdmission_${spatial_admission_case} PROPERTIES TIMEOUT 30)
endforeach()
