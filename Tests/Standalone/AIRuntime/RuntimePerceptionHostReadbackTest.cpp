#include "AIRuntime/RuntimeWorker.h"
#include "Foliage/Bake/FoliageCook.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "Perception host readback line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
template <typename T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value) { std::memcpy(Bytes.data(), &Value, sizeof(T)); }
	bool Matches(const T& Value) const { return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0; }
};
// A broken native join must fail the test without holding up the remaining suite.
class FWatchdog
{
public:
	FWatchdog() : Thread([this]
	{
		std::unique_lock Lock(Mutex);
		if (!Changed.wait_for(Lock, std::chrono::seconds(15), [this] { return bDone; }))
		{
			std::fprintf(stderr, "Perception host readback cleanup timed out\n");
			std::_Exit(3);
		}
	}) {}
	~FWatchdog()
	{
		{ std::lock_guard Lock(Mutex); bDone = true; }
		Changed.notify_one(); Thread.join();
	}
private:
	std::mutex Mutex;
	std::condition_variable Changed;
	bool bDone = false;
	std::thread Thread;
};
bool WaitForTick(FRuntimeWorker& Worker, bool Stopped)
{
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (std::chrono::steady_clock::now() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Worker.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready)
		{
			if (Stopped ? Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped : Observation.Runtime.Clock.Tick >= 2)
			{
				return Observation.Status == ERuntimeWorkerStatus::Ready;
			}
		}
		else if (Status != ERuntimeWorkerStatus::Busy) { return false; }
		std::this_thread::yield();
	}
	return false;
}
bool NativeLiveReadback()
{
	FWatchdog Watchdog;
	Foliage::FFoliageCookedData Geometry;
	REQUIRE(Geometry.Profiles.TryResize(1) && Geometry.Placements.TryResize(1) && Geometry.Tiles.TryResize(1));
	Geometry.Profiles[0].Key = 1; Geometry.Profiles[0].SourceHash = 17; Geometry.Profiles[0].SamplingVersion = 1;
	Geometry.Profiles[0].RadiiMetres = {1, 1, 1}; Geometry.Profiles[0].SigmaLow = 1; Geometry.Profiles[0].SigmaHigh = 1;
	Geometry.Placements[0].Key = 2; Geometry.Placements[0].ProfileKey = 1; Geometry.Placements[0].CentreMetres = {2, 2, 2};
	Geometry.Tiles[0] = {0, 0, true, {}};
	Foliage::FFoliageCookedBytes Cooked;
	REQUIRE(Foliage::FFoliageCook::Encode(Geometry, {}, Cooked) == Foliage::EFoliageBuildStatus::Ready);
	FRuntimeFoliageSceneView SceneView; SceneView.Key = {9, 3}; SceneView.CookedGeometry = Cooked;
	FRuntimeFoliageSceneLease Scene;
	REQUIRE(PrepareFoliageScene(SceneView, {}, Scene) == EFoliageSceneStatus::Ready);
	const auto Canonical = Scene.GetContext()->GetBytes();
	REQUIRE(!Canonical.empty() && Canonical.size() < 4096);
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 4; Config.MaxStageOutputBytes = 65536;
	Config.MaxReservedBytes = 256ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 1; Config.Admission.MaxSnapshotBytes = 4096; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Admission.TraceRecordsPerStream = 32; Config.Admission.MaxReplayRecords = 64;
	Config.Stimulus.bEnabled = true; Config.Stimulus.CategoryCount = 1;
	Config.Stimulus.Categories[0] = {1, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Config.Foliage.bEnabled = true;
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner;
	REQUIRE(Runtime && Runtime->Prepare(Config) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Runtime->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Runtime, Owner, {false}) == ERuntimeWorkerStatus::Ready);
	FRuntimeFoliagePublisher Publisher;
	ERuntimeStatus Acquired = ERuntimeStatus::Busy;
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (Acquired == ERuntimeStatus::Busy && std::chrono::steady_clock::now() < Deadline)
	{
		Acquired = Worker.AcquireFoliagePublisher(Publisher);
		if (Acquired == ERuntimeStatus::Busy) { std::this_thread::yield(); }
	}
	REQUIRE(Acquired == ERuntimeStatus::Ready);
	FRuntimeFoliageKey Key;
	REQUIRE(Publisher.TryPublish(Scene, Key) == EFoliageSceneStatus::Ready && Key == SceneView.Key);
	FPerceptionReplaySetup Setup; Setup.SceneManifestCount = 99; const FSaved SavedSetup(Setup);
	REQUIRE(Worker.ReadPerceptionReplaySetup(Setup) == ERuntimeStatus::InvalidTransition && SavedSetup.Matches(Setup));
	REQUIRE(Worker.RequestResume() == ERuntimeWorkerStatus::Ready);
	const bool Advanced = WaitForTick(Worker, false);
	const auto Requested = Worker.RequestStop();
	const bool Stopped = WaitForTick(Worker, true);
	const auto Joined = Worker.Join();
	REQUIRE(Advanced && Requested == ERuntimeWorkerStatus::Ready && Stopped && Joined == ERuntimeWorkerStatus::Ready);
	REQUIRE(Worker.ReadPerceptionReplaySetup(Setup) == ERuntimeStatus::Ready && Setup.Config == Config && Setup.SceneManifestCount == 1);
	std::array<std::byte, 4096> Bytes; Bytes.fill(std::byte{0xa5});
	const FSaved SavedBytes(Bytes);
	Key = {77, 88}; std::size_t Written = 999;
	REQUIRE(Worker.CopyPerceptionScene(0, std::span{Bytes}.first(Canonical.size() - 1), Key, Written) == ERuntimeStatus::CapacityExceeded
		&& SavedBytes.Matches(Bytes) && Key == FRuntimeFoliageKey{77, 88} && Written == 999);
	REQUIRE(Worker.CopyPerceptionScene(0, Bytes, Key, Written) == ERuntimeStatus::Ready && Key == SceneView.Key && Written == Canonical.size()
		&& std::equal(Canonical.begin(), Canonical.end(), Bytes.begin()));
	std::array<FFoliageSceneVisibility, 8> Visibility{}; const FSaved SavedVisibility(Visibility); std::size_t Count = 999;
	REQUIRE(Worker.CopyPerceptionSceneVisibility({}, Count) == ERuntimeStatus::CapacityExceeded && SavedVisibility.Matches(Visibility) && Count == 999);
	REQUIRE(Worker.CopyPerceptionSceneVisibility(Visibility, Count) == ERuntimeStatus::Ready && Count == 1
		&& Visibility[0].Tick == 1 && Visibility[0].PublishedPrefix == 1);
	Key = {77, 88};
	REQUIRE(Publisher.TryPublish(Scene, Key) == EFoliageSceneStatus::Closed && Key == FRuntimeFoliageKey{77, 88});
	FVisionDispatchRecord Dispatch; Dispatch.Tick = 999; const FSaved SavedDispatch(Dispatch); const FSaved ExportedBytes(Bytes); Written = 999;
	REQUIRE(Worker.CopyPerceptionVisionDispatch(0, Bytes, Dispatch, Written) == ERuntimeStatus::InvalidTransition
		&& SavedDispatch.Matches(Dispatch) && ExportedBytes.Matches(Bytes) && Written == 999);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	const FSaved ExportedSetup(Setup); const FSaved ExportedVisibility(Visibility); Count = 999;
	REQUIRE(Worker.ReadPerceptionReplaySetup(Setup) == ERuntimeStatus::NotPrepared && ExportedSetup.Matches(Setup));
	REQUIRE(Worker.CopyPerceptionScene(0, Bytes, Key, Written) == ERuntimeStatus::NotPrepared
		&& ExportedBytes.Matches(Bytes) && Key == FRuntimeFoliageKey{77, 88} && Written == 999);
	REQUIRE(Worker.CopyPerceptionSceneVisibility(Visibility, Count) == ERuntimeStatus::NotPrepared && ExportedVisibility.Matches(Visibility) && Count == 999);
	REQUIRE(Worker.CopyPerceptionVisionDispatch(0, Bytes, Dispatch, Written) == ERuntimeStatus::NotPrepared
		&& SavedDispatch.Matches(Dispatch) && ExportedBytes.Matches(Bytes) && Written == 999);
	return true;
}
}
int main()
{
	return NativeLiveReadback() ? 0 : 1;
}
