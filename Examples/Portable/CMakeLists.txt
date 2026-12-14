cmake_minimum_required(VERSION 3.20)
project(NexusRuntimePortableClient LANGUAGES CXX)

include("${CMAKE_CURRENT_LIST_DIR}/../../CMake/NexusAIRuntime.cmake")
nexus_add_airuntime()

add_executable(NexusRuntimeClient NexusRuntimeClient.cpp)
target_link_libraries(NexusRuntimeClient PRIVATE Nexus::AIRuntime)
target_compile_features(NexusRuntimeClient PRIVATE cxx_std_20)
set_target_properties(NexusRuntimeClient PROPERTIES CXX_EXTENSIONS OFF)
nexus_compile_without_exceptions(NexusRuntimeClient)
