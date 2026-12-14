#include "SpatialWorldFixture.h"
#include "SpatialPreviewTestFactories.h"
#include "SpatialPreviewClientTestDriver.h"
#include "Spatial/SpatialEditorPreviewController.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
using FDriver = FSpatialPreviewClientTestDriver;
using FFactories = FSpatialPreviewTestFactories;
namespace
{
FSpatialRuntimeQueryRequest WorldHostQuery(FSpatialRevision Revision, FSpatialQueryProviders Providers)
{
	FSpatialRuntimeQueryRequest Query;
	Query.Revision = Revision;
	Query.Definition.Id = 81;
	Query.Definition.ResultLimit = 1;
	Query.Origin.Position = {-1, 0, 0};
	Query.Target = {2, 0, 0.65};
	Query.Providers = Providers;
	Query.bCollectDiagnostics = true;
	return Query;
}
bool WorldHostIsolated(FAutomationTestBase& Test)
{
	if (FFactories::IsIsolated()) { return true; }
	Test.AddInfo(TEXT("SKIPPED: fake-provider world fixture requires native companion plugins disabled."));
	return false;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldHostTest, "NexusAI.Spatial.WorldHost.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialWorldHostTest::RunTest(const FString&)
{
	if (!WorldHostIsolated(*this)) { return true; }
	FSpatialWorldProbe Probe;
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Isolated world and independent manual host initialize"), World.Start() && World.StartRuntime())) { return false; }
	FSpatialSourceKey Source;
	const auto Sentinel = Source;
	TestTrue(TEXT("Missing native source preserves caller output"),
		PublishSpatialUnrealSource(World.GetNativeClientHandle(), FFactories::Initial, Source) == ESpatialStatus::Unavailable && Source == Sentinel);
	FFactories Factories(Probe);
	if (!TestTrue(TEXT("Publish native source after factory appearance"), FFactories::Publish(Probe, FFactories::Initial))) { return false; }
	for (std::size_t Index = 0; Index < 4; ++Index) { if (!FDriver::Step(World)) { return false; } }
	FSpatialClientTileToken Tile;
	if (!TestTrue(TEXT("Tile registration recovers after unavailable providers"), FDriver::Register(World, FFactories::Initial, Tile))) { return false; }
	FSpatialClientArtifactLease Old;
	if (!TestTrue(TEXT("External I/O and explicit AI advancement publish wall cover"), FDriver::Cover(World, Tile, Old, FFactories::Initial))) { return false; }
	FSpatialCoverArtifactView OldView;
	if (!TestTrue(TEXT("Owned cover has exact source and obstacle"), Old && Old->GetCoverView(OldView)
		&& OldView.Revision == FFactories::Initial && !OldView.Points.empty() && OldView.Points.front().Obstacle == 17)) { return false; }
	const auto Client = World.GetClientSession();
	TestTrue(TEXT("Unpublished update is accepted as a bounded request"),
		Client->TryRequestRevision(Tile, FFactories::Updated, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued);
	if (!TestTrue(TEXT("Failed update remains observable"), FDriver::Until(World, [&]()
	{
		FSpatialClientTileMirror Mirror;
		return Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.Observation.Requested == FFactories::Updated && !Mirror.Observation.bCoverQueued
			&& !Mirror.Observation.bCoverBusy && Mirror.Observation.CoverStatus != ESpatialStatus::Pending;
	}))) { return false; }
	TestTrue(TEXT("Failed update preserves prior immutable bytes"), Old->GetCoverView(OldView) && OldView.Revision == FFactories::Initial);
	if (!TestTrue(TEXT("Retry extracts exact updated source"), FFactories::Publish(Probe, FFactories::Updated)
		&& World.PublishSource(FFactories::Updated)
		&& Client->TryRequestRevision(Tile, FFactories::Updated, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued)) { return false; }
	FSpatialClientArtifactLease Updated;
	if (!TestTrue(TEXT("New requested revision replaces active cover"), FDriver::Cover(World, Tile, Updated, FFactories::Updated))) { return false; }
	FSpatialCoverArtifactView UpdatedView;
	TestTrue(TEXT("Old lease remains unchanged through replacement"), Updated->GetCoverView(UpdatedView)
		&& UpdatedView.Revision == FFactories::Updated && Old->GetCoverView(OldView) && OldView.Revision == FFactories::Initial);
	TestTrue(TEXT("Retirement invalidates local request ownership independently of native ACK"),
		Client->RequestRetireTile(Tile).Status == ESpatialClientStatus::Queued);
	if (!TestTrue(TEXT("Retired ticket drains in the bounded client"), FDriver::Until(World, [&]()
	{
		FSpatialClientTileMirror Mirror;
		return Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::StaleToken;
	}))) { return false; }
	FSpatialClientTileToken Replacement;
	if (!TestTrue(TEXT("Reopened tile cannot alias old client generation"), FDriver::Register(World, FFactories::Updated, Replacement)
		&& Replacement != Tile)) { return false; }
	Probe.bHoldsResults = true;
	World.Stop();
	TestFalse(TEXT("World teardown releases native work safely"), Probe.bDestroyedWithPending);
	return TestTrue(TEXT("Owned artifacts outlive world and provider destruction"), Old->GetCoverView(OldView)
		&& Updated->GetCoverView(UpdatedView) && OldView.Revision == FFactories::Initial
		&& UpdatedView.Revision == FFactories::Updated && !Old->GetBytes().empty());
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldAdmissionTest, "NexusAI.Spatial.WorldHost.Admission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialWorldAdmissionTest::RunTest(const FString&)
{
	if (!WorldHostIsolated(*this)) { return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Prepare one bounded service before any hot submission"), World.Start() && World.StartRuntime())) { return false; }
	std::array<FSpatialClientTileToken, 3> Tiles{};
	for (std::size_t Index = 0; Index < Tiles.size(); ++Index)
	{
		const FSpatialRevision Revision{{1, 9 + Index}, 1, 1, 1};
		if (!TestTrue(TEXT("Register independent inputs in bounded slots"), FFactories::Publish(Probe, Revision, Index)
			&& FDriver::Register(World, Revision, Tiles[Index]))) { return false; }
	}
	std::uint64_t TotalBegins = 0;
	bool bBounded = true;
	for (std::size_t Step = 0; Step < 64; ++Step)
	{
		if (!FDriver::Step(World)) { return false; }
		FSpatialServiceDiagnostics Diagnostics;
		if (World.GetRuntimeHost()->ReadSpatialServiceDiagnostics(Diagnostics) != ERuntimeStatus::Ready) { return false; }
		bBounded &= Diagnostics.CoverBeginCalls <= 2;
		TotalBegins += Diagnostics.CoverBeginCalls;
	}
	if (!bBounded || TotalBegins != 3)
	{
		AddInfo(FString::Printf(TEXT("AdmissionDiag bounded=%d totalBegins=%llu expected=3"), bBounded, static_cast<uint64>(TotalBegins)));
	}
	TestTrue(TEXT("Admission preserves two tile begins per step and visits each input"), bBounded && TotalBegins == 3);
	std::array<FSpatialClientArtifactLease, 3> Artifacts;
	for (std::size_t Index = 0; Index < Tiles.size(); ++Index)
	{
		FSpatialCoverArtifactView View;
		if (!TestTrue(TEXT("Deferred tile publishes its own immutable revision"), FDriver::Cover(World, Tiles[Index], Artifacts[Index], {{1, 9 + Index}, 1, 1, 1})
			&& Artifacts[Index]->GetCoverView(View) && View.Revision.Key.Tile == 9 + Index)) { return false; }
	}
	const auto Client = World.GetClientSession();
	FSpatialClientQueryToken Query;
	{
		const RuntimeSupport::FAllocationFailureScope NoAllocations(0);
		TestTrue(TEXT("Prepared query enqueue does not lazily allocate"),
			Client->TrySubmitQuery(Tiles[0], WorldHostQuery(FFactories::Initial, World.GetQueryProviders()), Query).Status == ESpatialClientStatus::Queued);
	}
	FSpatialClientArtifactLease Result;
	TestTrue(TEXT("Prepared query completes through the same provider service"), FDriver::Query(World, Query, Result) == ESpatialStatus::Ready);
	Factories.ReplacePhysics();
	for (std::size_t Step = 0; Step < 4; ++Step) { if (!FDriver::Step(World)) { return false; } }
	FSpatialCoverArtifactView View;
	TestTrue(TEXT("Provider replacement retains acquired immutable cover"), Artifacts[0]->GetCoverView(View) && View.Revision == FFactories::Initial);
	TestTrue(TEXT("Release query ownership is nonblocking"), Client->RequestReleaseQuery(Query).Status == ESpatialClientStatus::Queued);
	World.Stop();
	return TestFalse(TEXT("Replacement never destroys a provider with attached pending native work"), Probe.bDestroyedWithPending);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldQueryIngressTest, "NexusAI.Spatial.WorldHost.QueryIngress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialWorldQueryIngressTest::RunTest(const FString&)
{
	if (!WorldHostIsolated(*this)) { return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World, Foreign;
	if (!TestTrue(TEXT("Independent worlds own isolated sessions"), FFactories::Publish(Probe, FFactories::Initial)
		&& World.Start() && World.StartRuntime() && Foreign.Start() && Foreign.StartRuntime())) { return false; }
	FSpatialClientTileToken Tile, ForeignTile;
	if (!TestTrue(TEXT("Same logical tile is independently registered"), FDriver::Register(World, FFactories::Initial, Tile)
		&& FDriver::Register(Foreign, FFactories::Initial, ForeignTile))) { return false; }
	const auto Client = World.GetClientSession();
	const auto Other = Foreign.GetClientSession();
	FSpatialClientTileMirror Mirror;
	TestTrue(TEXT("Foreign token cannot read, request or retire another session"),
		Other->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::StaleToken
		&& Other->TryRequestRevision(Tile, FFactories::Initial, Foreign.GetCoverProviders()).Status == ESpatialClientStatus::StaleToken
		&& Other->RequestRetireTile(Tile).Status == ESpatialClientStatus::StaleToken);
	FSpatialClientQueryToken Out;
	const auto Sentinel = Out;
	TestTrue(TEXT("Foreign token query rejects before submission and preserves output"),
		Other->TrySubmitQuery(Tile, WorldHostQuery(FFactories::Initial, Foreign.GetQueryProviders()), Out).Status == ESpatialClientStatus::StaleToken
		&& Out == Sentinel);
	FSpatialClientArtifactLease Cover;
	if (!FDriver::Cover(World, Tile, Cover, FFactories::Initial)) { return false; }
	auto Input = WorldHostQuery(FFactories::Initial, World.GetQueryProviders());
	Input.Sequence = 9;
	TestTrue(TEXT("Caller-assigned query ordinal is rejected before native projection"),
		Client->TrySubmitQuery(Tile, Input, Out).Status == ESpatialClientStatus::InvalidInput && Out == Sentinel);
	Input.Sequence = 0;
	std::array<FSpatialClientQueryToken, 16> Queries{};
	for (auto& Query : Queries)
	{
		if (!TestTrue(TEXT("Reserve prepared query slots"), Client->TrySubmitQuery(Tile, Input, Query).Status == ESpatialClientStatus::Queued)) { return false; }
	}
	TestTrue(TEXT("Capacity rejects before native acquisition"),
		Client->TrySubmitQuery(Tile, Input, Out).Status == ESpatialClientStatus::Full && Out == Sentinel);
	TestTrue(TEXT("Retirement fences all dependent requests without external acknowledgements"),
		Client->RequestRetireTile(Tile).Status == ESpatialClientStatus::Queued);
	World.Stop();
	TestTrue(TEXT("Foreign world continues after the first world stops"), FDriver::Step(Foreign));
	FSpatialCoverArtifactView View;
	return TestTrue(TEXT("Retained publication remains valid after source close"), Cover->GetCoverView(View) && View.Revision == FFactories::Initial);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialWorldPreviewReentryTest, "NexusAI.Spatial.WorldHost.PreviewReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialWorldPreviewReentryTest::RunTest(const FString&)
{
	if (!WorldHostIsolated(*this)) { return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Prepare explicit native source and editor world"), World.Start() && FFactories::Publish(Probe, FFactories::Initial))) { return false; }
	Editor::FSpatialEditorPreviewController Controller;
	auto Input = WorldHostQuery(FFactories::Initial, {});
	FSpatialCookedQueryLease Definition;
	if (!TestTrue(TEXT("Prepare captured definition"), FSpatialCookedQuery::Cook(Input.Definition, Definition) == ESpatialStatus::Ready)) { return false; }
	auto Complete = [&]()
	{
		for (std::size_t Step = 0; Step < FDriver::MaxSteps && Controller.IsPending(); ++Step)
		{
			(void)Controller.Pump();
			FRuntimeAdvanceResult Advanced;
			if (Controller.AdvanceTicks(1, Advanced) != ERuntimeStatus::Ready) { return false; }
			World.Step();
			(void)Controller.Pump();
		}
		return Controller.GetStatus() == ESpatialStatus::Ready;
	};
	if (!TestTrue(TEXT("Start independent manual preview"), Controller.Begin(*World.GetWorld(), Definition, Input,
		{EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending && Complete())) { return false; }
	const auto Prior = Controller.GetPreview().GetResult();
	Controller.Close();
	const auto OldEpoch = Editor::Tests::FSpatialEditorPreviewTestAccess::ReadEpoch(Controller);
	for (std::size_t Index = 0; Index < 18; ++Index)
	{
		if (!TestTrue(TEXT("Closing pending previews permits immediate fresh generations"),
			Controller.Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending)) { return false; }
		Controller.Close();
		TestFalse(TEXT("Close releases pending local ownership without provider ACK"), Controller.IsPending());
	}
	TestTrue(TEXT("Every reentry fences old generations"), Editor::Tests::FSpatialEditorPreviewTestAccess::ReadEpoch(Controller) > OldEpoch);
	auto Forged = Input;
	++Forged.Revision.Navigation;
	TestTrue(TEXT("Forged explicit revision rejects and preserves last complete artifact"),
		Controller.Begin(*World.GetWorld(), Definition, Forged, {EUnrealRuntimeHostMode::Manual}) != ESpatialStatus::Pending
		&& Controller.GetPreview().GetResult().get() == Prior.get());
	Probe.bRejectsProjection = true;
	TestTrue(TEXT("Empty origin is an accepted asynchronous query"),
		Controller.Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending);
	(void)Complete();
	FSpatialQueryArtifactView EmptyView;
	const auto EmptyArtifact = Controller.GetPreview().GetResult();
	TestTrue(TEXT("Completed Empty atomically publishes zero rows while retained prior bytes survive"),
		Controller.GetStatus() == ESpatialStatus::Empty && EmptyArtifact && EmptyArtifact.get() != Prior.get()
		&& EmptyArtifact->GetQueryView(EmptyView) && EmptyView.Rows.empty() && !Prior->GetBytes().empty());
	Probe.bRejectsProjection = false;
	Controller.Close();
	World.Stop();
	return TestTrue(TEXT("Pure displayed artifact outlives controller/world close"), Prior && !Prior->GetBytes().empty());
}
}
#endif
