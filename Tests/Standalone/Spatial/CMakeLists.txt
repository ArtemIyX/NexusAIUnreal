cmake_minimum_required(VERSION 3.20)
project(NexusSpatial LANGUAGES CXX)

include(CTest)
include(../NexusRuntimeCompile.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(spatial "../../../Source/NexusSpatial" ABSOLUTE)
add_library(NexusSpatial STATIC
    "${spatial}/Private/SpatialNavSnapshot.cpp"
    "${spatial}/Private/SpatialReachabilityRequest.cpp")
target_compile_features(NexusSpatial PUBLIC cxx_std_20)
target_compile_definitions(NexusSpatial PUBLIC NEXUSSPATIAL_API=)
target_include_directories(NexusSpatial PUBLIC "${spatial}/Public")
nexus_link_runtime_support(NexusSpatial PUBLIC)
nexus_compile_without_exceptions(NexusSpatial)

add_executable(SpatialProviderTest SpatialProviderTest.cpp SpatialFakeNav.cpp SpatialFakePhysics.cpp)
target_link_libraries(SpatialProviderTest PRIVATE NexusSpatial)
nexus_compile_without_exceptions(SpatialProviderTest)
add_test(NAME SpatialProviderTest COMMAND SpatialProviderTest)
