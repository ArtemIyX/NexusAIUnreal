cmake_minimum_required(VERSION 3.20)
project(NexusRuntimeMinimal LANGUAGES CXX)

include("${CMAKE_CURRENT_LIST_DIR}/../../CMake/NexusAIRuntime.cmake")
nexus_add_airuntime()

add_executable(NexusRuntimeMinimal main.cpp)
target_link_libraries(NexusRuntimeMinimal PRIVATE Nexus::AIRuntime)
set_target_properties(NexusRuntimeMinimal PROPERTIES CXX_EXTENSIONS OFF)
nexus_compile_without_exceptions(NexusRuntimeMinimal)
