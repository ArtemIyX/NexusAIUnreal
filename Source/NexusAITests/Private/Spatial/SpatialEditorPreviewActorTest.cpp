#include "SpatialWorldFixture.h"
#include "SpatialPreviewTestFactories.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "../Runtime/RuntimeWorldFixture.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
using namespace Editor;
namespace
{
struct FPreviewDestroyOnCreate
{
	ANexusSpatialQueryPreview* Actor = nullptr;
	FSpatialWorldProbe* Probe = nullptr;
	bool bCalled = false;
	static void Destroy(void* Context) noexcept
	{
		auto& Self = *static_cast<FPreviewDestroyOnCreate*>(Context);
		Self.Probe->OnNavCreate = nullptr;
		Self.bCalled = true;
		(void)Self.Actor->Destroy();
	}
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewActorReentryTest, "NexusAI.Spatial.WorldHost.PreviewActorReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewActorReentryTest::RunTest(const FString&)
{
	if (!FSpatialPreviewTestFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Actor reentry requires isolated fake providers.")); return true; }
	FSpatialWorldProbe Probe;
	FSpatialPreviewTestFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Create actual editor world"), World.Start(EWorldType::Editor))) { return false; }
	TStrongObjectPtr<ANexusSpatialQueryPreview> Marker(World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>());
	TStrongObjectPtr<UNexusSpatialQuery> Asset(NewObject<UNexusSpatialQuery>());
	if (!Marker.IsValid() || !Asset.IsValid()) { return false; }
	TestTrue(TEXT("Actor terrain forwarding rejects a cold preview without hidden preparation"),
		Marker->TryQueueTerrain({}, {}).Status == ESpatialClientStatus::Closed);
	Asset->QueryId = 612; Asset->Radius = 2.0;
	Marker->Query = Asset.Get();
	FPreviewDestroyOnCreate Callback{Marker.Get(), &Probe};
	Probe.OnNavCreate = &FPreviewDestroyOnCreate::Destroy; Probe.CallbackContext = &Callback;
	const auto Before = Editor::Tests::FSpatialEditorPreviewTestAccess::ReadResources();
	Marker->RunPreview();
	TestTrue(TEXT("DestroyActor reentry fences tentative controller before publication"),
		Callback.bCalled && Marker->IsActorBeingDestroyed() && !Marker->IsRunningPreview()
		&& !Marker->GetPreview().GetResult()
		&& Editor::Tests::FSpatialEditorPreviewTestAccess::ReadResources() == Before);
	Marker.Reset();
	World.Stop();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewIndependentClockTest, "NexusAI.Spatial.WorldHost.PreviewIndependentClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewIndependentClockTest::RunTest(const FString&)
{
	if (!FSpatialPreviewTestFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Preview clock fixture requires isolated fake providers.")); return true; }
	FSpatialWorldProbe Probe;
	FSpatialPreviewTestFactories Factories(Probe);
	FSpatialWorldFixture FirstWorld, SecondWorld;
	if (!TestTrue(TEXT("Two external worlds start without a shared AI clock"), FirstWorld.Start() && SecondWorld.Start()
		&& FSpatialPreviewTestFactories::Publish(Probe, FSpatialPreviewTestFactories::Initial))) { return false; }
	FSpatialRuntimeQueryRequest Input;
	Input.Revision = FSpatialPreviewTestFactories::Initial; Input.Definition.Id = 81;
	Input.Origin.Position = {-1, 0, 0}; Input.Target = {2, 0, 0.65};
	FSpatialCookedQueryLease Definition;
	if (FSpatialCookedQuery::Cook(Input.Definition, Definition) != ESpatialStatus::Ready) { return false; }
	const auto InitialResources = Editor::Tests::FSpatialEditorPreviewTestAccess::ReadResources();
	FSpatialEditorPreviewController First, Second;
	if (!TestTrue(TEXT("Automatic independent preview workers are the default"),
		First.Begin(*FirstWorld.GetWorld(), Definition, Input) == ESpatialStatus::Pending
		&& Second.Begin(*SecondWorld.GetWorld(), Definition, Input) == ESpatialStatus::Pending)) { return false; }
	auto FirstHost = Editor::Tests::FSpatialEditorPreviewTestAccess::GetHost(First);
	auto SecondHost = Editor::Tests::FSpatialEditorPreviewTestAccess::GetHost(Second);
	FRuntimeAdvanceResult Sentinel; Sentinel.EndTick = 123;
	TestTrue(TEXT("Automatic preview refuses manual simulation advancement"),
		First.AdvanceTicks(1, Sentinel) == ERuntimeStatus::InvalidTransition && Sentinel.EndTick == 123);
	std::uint64_t Before = 0, After = 0;
	TestTrue(TEXT("AI strictly advances after GT stall handshake before releasing blocked GT"),
		Nexus::AIRuntime::Tests::ProveRuntimeProgressDuringStall(FirstHost, Before, After) && After > Before);
	First.Close();
	FirstWorld.Stop();
	TestTrue(TEXT("Stopping one isolated preview leaves the peer advancing while GT remains stalled"),
		Nexus::AIRuntime::Tests::ProveRuntimeProgressDuringStall(SecondHost, Before, After) && After > Before);
	SecondWorld.Stop();
	FRuntimeWorkerObservation Observation;
	TestTrue(TEXT("World teardown joins its preview without another client/native pump"),
		SecondHost->TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.bJoined
		&& Editor::Tests::FSpatialEditorPreviewTestAccess::ReadResources().Pumps == InitialResources.Pumps
		&& Editor::Tests::FSpatialEditorPreviewTestAccess::ReadResources().NativeClients == InitialResources.NativeClients);
	Second.Close();
	return TestFalse(TEXT("Silent native work never outlives its external provider owner"), Probe.bDestroyedWithPending);
}
}
#endif
