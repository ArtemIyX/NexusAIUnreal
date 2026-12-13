cmake_minimum_required(VERSION 3.20)
project(NexusRuntimePortableClient LANGUAGES CXX)

# Checkpoint27 replaces this temporary source-target import with the portable package helper.
if(NOT TARGET NexusAIRuntime)
    set(BUILD_TESTING OFF CACHE BOOL "Do not register standalone tests for the example" FORCE)
    add_subdirectory("../../Tests/Standalone/AIRuntime" "${CMAKE_CURRENT_BINARY_DIR}/runtime")
endif()

add_executable(NexusRuntimeClient NexusRuntimeClient.cpp)
target_link_libraries(NexusRuntimeClient PRIVATE NexusAIRuntime Threads::Threads)
target_compile_features(NexusRuntimeClient PRIVATE cxx_std_20)
nexus_compile_without_exceptions(NexusRuntimeClient)
