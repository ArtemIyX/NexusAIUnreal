# Minimal portable consumer

This small consumer links only `Nexus::AIRuntime`. It includes public runtime headers and reuses the public value-only example setup to enable Utility, Spatial, Stimulus, Hearing, Vision, Attention, Beliefs, Blackboard, Actions and both planners, plus their immutable catalogs. No Unreal, ECS, module registration, private runtime include or World access enters the consumer.

Preparation is cold and fallible. The native worker owns its clock; the app requests Stop and Join without submitting client work or requiring intention acknowledgments. Immediate shutdown does not guarantee a completed tick and is not a pipeline behavior test. Use ../Portable for the longer causal client scenario.

The pure build entry has one idempotent public function:

```cmake
include("/path/to/NexusAI/CMake/NexusAIRuntime.cmake")
nexus_add_airuntime()
add_executable(MyClient main.cpp)
target_link_libraries(MyClient PRIVATE Nexus::AIRuntime)
```

CMake3.20 or newer is required. The stable underlying target remains `NexusAIRuntime`. The helper creates only libraries and required platform dependencies, with no project(), CTest, test targets, BUILD_TESTING/cache override or Engine discovery. C++20 and public module include directories propagate from the library. Private source directories remain private. Existing per-domain helper files under Tests/Standalone are reused as pure library recipes; distribute the full checkout's CMake, Source and those helper files together.

Windows selects RuntimeWorkerPlatformWindows.cpp; Linux selects RuntimeWorkerPlatformPosix.cpp; other systems select the explicit unsupported backend. C++ exceptions remain disabled for the library and this consumer. Existing strict floating-point options, Threads linkage, blank portable API decoration and NEXUS_RUNTIME_SUPPORT_UNREAL=0 remain selected. Platform selection is source configuration, not platform execution evidence.

When standalone execution is authorized, from the plugin root:

```text
cmake -S Examples/Minimal -B out/portable-minimal
cmake --build out/portable-minimal --target NexusRuntimeMinimal --config Debug
```

For a single-configuration generator, select the desired configuration at configure time. These commands are delivered unexecuted. No standalone configure, compiler/build, client/test/fault/performance/Insights, Game or packaging execution was performed for checkpoint27. Root owns Editor compilation; portable linkage, platform behavior and broader verification remain deferred.
