cmake_minimum_required(VERSION 3.20)
project(NexusRuntimeSupport LANGUAGES CXX)

include(CTest)
include(../NexusRuntimeCompile.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(NexusRuntimeSupportTest RuntimeSupportTest.cpp)
target_compile_features(NexusRuntimeSupportTest PRIVATE cxx_std_20)
nexus_link_runtime_support(NexusRuntimeSupportTest PRIVATE)
nexus_compile_without_exceptions(NexusRuntimeSupportTest)
add_test(NAME NexusRuntimeSupportTest COMMAND NexusRuntimeSupportTest)
