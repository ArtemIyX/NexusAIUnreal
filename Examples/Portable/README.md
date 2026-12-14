# Portable runtime client

This example uses public portable C++20 headers and ordinary request/reply endpoints. The same header is included by the focused Editor fixture. No Unreal, ECS, World, private runtime state or backend connection is needed by the client.

`FScenario::Prepare` cold prepares immutable Utility, Conditions, GOAP, HTN and HFSM data, endpoint storage and bounded fake Spatial provider storage. It returns a paused runtime and owner. Transfer to `FRuntimeWorker` (or an Editor host) to let that host own the AI clock. A manual fixture may resume and step explicitly; `Pump` never steps, sleeps or reads a clock.

The first pipeline emits a sound, observes a committed Beliefs track, supplies that copied knowledge as a Utility fact, reads actual option75, then starts preprepared action2601. The second pipeline waits for actual delayed Spatial provider replies and a nonempty result, writes and reads back a committed Bool fact, requests GOAP action71 and HTN operator72, then starts preprepared actions2602/2603. Every Begin is read, completed and explicitly acknowledged. Client inactivity does not stop the runtime clock or require an acknowledgment for shutdown. Pending external work remains governed by runtime cancellation and expiry.

RequiredOnly enables the modules used by these pipelines. AllEnabled additionally enables Vision, Foliage, navigation catalog and Reservations. It also publishes in-memory Foliage and navigation snapshots; the Spatial source catalog and two logical exposure identities sharing one raster are retained. Before Stop, pause, call `PublishNeverVisible`, then Stop without resuming: the fourth cold HFSM revision remains in the manifest beyond the visible prefix.

`FArchive` owns the complete replay setup and every exported manifest, visibility history, dispatch, admission request/reply/snapshot, control, stopped plan and intention journal. Keep it alive through `PrepareRuntimeReplay`. Use fresh scenario and archive objects for each live/replay run. Capture into a fresh archive after Stop/Join. `FScenario::CaptureStopped` additionally copies the public observer's full per-tick publication metadata and bytes; use this for live and replay comparisons. `Equivalent` compares fields/canonical bytes, never object representations or digests. Cold archive allocation is fallible; failed capture is rejected and may leave a partial archive, which must not be replayed.

Explicit example bounds: two streams,128 trace records per stream,256 total records, eight revisions per catalog,512 ticks,64MiB publication arena,1MiB canonical envelope per revision. Overflow is a failure, not truncation. These are configuration bounds, with no measured sufficiency or performance claim. The native main uses a15-second watchdog only for failure cleanup, and always requests Stop and Join.

CMake now uses the pure `../../CMake/NexusAIRuntime.cmake` entry: include it and call `nexus_add_airuntime()` to create the stable `NexusAIRuntime` library and `Nexus::AIRuntime` alias. This example links the alias; it does not import the standalone test project or change BUILD_TESTING/cache policy. Repeated calls reuse the same library. The helper reuses pure per-domain recipes under Tests/Standalone, so keep those files with CMake and Source when distributing the checkout. See ../Minimal for a short public-only consumer.

When standalone execution is authorized, from the plugin root:

```text
cmake -S Examples/Portable -B out/portable-client
cmake --build out/portable-client --target NexusRuntimeClient --config Debug
```

These commands remain unexecuted. No standalone configure, build, client execution, tests, fault sweeps or performance runs were performed for checkpoint27; Root owns Editor compilation. Portable linkage, platform behavior and behavioral replay evidence remain deferred.
