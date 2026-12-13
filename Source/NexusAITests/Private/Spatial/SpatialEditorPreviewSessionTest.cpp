#include "SpatialWorldFixture.h"
#include "SpatialPreviewTestFactories.h"
#include "SpatialPreviewClientTestDriver.h"
#include "Spatial/SpatialEditorPreviewController.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "UObject/StrongObjectPtr.h"
#include "Async/Async.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
using namespace Editor;
using FPreviewAccess = Editor::Tests::FSpatialEditorPreviewTestAccess;
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewSessionTest, "NexusAI.Spatial.WorldHost.OwnedPreviewSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewSessionTest::RunTest(const FString&)
{
	using FFactories = FSpatialPreviewTestFactories;
	if (!FFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Owned preview fake-provider test requires native companion plugins disabled.")); return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Prepare explicit source and external world"), World.Start() && FFactories::Publish(Probe, FFactories::Initial))) { return false; }
	FSpatialRuntimeQueryRequest Input;
	Input.Revision = FFactories::Initial; Input.Definition.Id = 81; Input.Definition.ResultLimit = 1;
	Input.Origin.Position = {-1, 0, 0}; Input.Target = {2, 0, 0.65};
	FSpatialCookedQueryLease Definition;
	if (FSpatialCookedQuery::Cook(Input.Definition, Definition) != ESpatialStatus::Ready) { return false; }
	const auto InitialResources = FPreviewAccess::ReadResources();
	auto ControllerOwner = RuntimeSupport::TryMakeUnique<FSpatialEditorPreviewController>();
	if (!ControllerOwner) { return false; }
	auto& Controller = *ControllerOwner;
	std::uint64_t CoverBegins = 0;
	auto Complete = [&]()
	{
		for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller.IsPending(); ++Step)
		{
			(void)Controller.Pump();
			FRuntimeAdvanceResult Out;
			if (Controller.AdvanceTicks(1, Out) != ERuntimeStatus::Ready) { return false; }
			FSpatialServiceDiagnostics Diagnostics;
			const auto Host = FPreviewAccess::GetHost(Controller);
			if (!Host || Host->ReadSpatialServiceDiagnostics(Diagnostics) != ERuntimeStatus::Ready) { return false; }
			CoverBegins += Diagnostics.CoverBeginCalls;
			World.Step();
			(void)Controller.Pump();
		}
		return Controller.GetStatus() == ESpatialStatus::Ready;
	};
	if (!TestTrue(TEXT("Prepare and complete isolated manual preview"), Controller.Begin(*World.GetWorld(), Definition, Input,
		{EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending && Complete())) { return false; }
	TestEqual(TEXT("Initial preview registration begins cover exactly once"), CoverBegins, std::uint64_t{1});
	auto Prior = Controller.GetPreview().GetResult();
	FSpatialQueryArtifactView View;
	if (!TestTrue(TEXT("Published display is backed by an owned immutable artifact"), Prior && Prior->GetQueryView(View)
		&& !View.Rows.empty() && Controller.GetPreview().GetDrawRecords().size() <= 281
		&& Controller.GetPreview().GetLabels().size() <= 8)) { return false; }
	const auto Resources = FPreviewAccess::ReadResources();
	for (std::uint32_t Mask : {1U, 2U, 4U})
	{
		FPreviewAccess::SetFailures(Mask);
		const auto Failed = Controller.Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual});
		FPreviewAccess::SetFailures(0);
		TestTrue(TEXT("Candidate startup failure preserves complete display and releases all candidate resources"),
			Failed == ESpatialStatus::AllocationFailure && Controller.GetPreview().GetResult().get() == Prior.get()
			&& FPreviewAccess::ReadResources() == Resources);
	}
	Controller.Close();
	if (!TestTrue(TEXT("Explicit short preview lifetime remains accepted"), Controller.Begin(*World.GetWorld(), Definition, Input,
		{EUnrealRuntimeHostMode::Manual, 1}) == ESpatialStatus::Pending)) { return false; }
	FRuntimeAdvanceResult ExpiredAdvance;
	TestTrue(TEXT("Explicit lifetime expires without requiring native I/O and preserves prior display"),
		Controller.AdvanceTicks(2, ExpiredAdvance) == ERuntimeStatus::Ready
		&& Controller.Pump() == ESpatialStatus::Expired && !Controller.IsPending()
		&& Controller.GetPreview().GetResult().get() == Prior.get());
	const auto CompletedHost = FPreviewAccess::GetHost(Controller);
	World.Stop();
	FRuntimeWorkerObservation Stopped;
	TestTrue(TEXT("World cleanup removes both registrations and joins while the controller stays alive"),
		CompletedHost->TryObserve(Stopped) == ERuntimeWorkerStatus::Ready && Stopped.bJoined
		&& FPreviewAccess::ReadResources().Pumps == InitialResources.Pumps
		&& FPreviewAccess::ReadResources().NativeClients == InitialResources.NativeClients
		&& Controller.GetPreview().GetResult().get() == Prior.get() && !Prior->GetBytes().empty());
	Controller.Close();
	if (!TestTrue(TEXT("A fresh external world permits another controller generation"), World.Start())) { return false; }
	const auto Epoch = FPreviewAccess::ReadEpoch(Controller);
	if (!TestTrue(TEXT("Pending reentry receives a fresh client generation"), Controller.Begin(*World.GetWorld(), Definition, Input,
		{EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending && FPreviewAccess::ReadEpoch(Controller) > Epoch)) { return false; }
	const auto ClosedClient = FPreviewAccess::GetClient(Controller);
	const auto ClosedTile = FPreviewAccess::GetTile(Controller);
	Probe.bHoldsResults = true;
	Controller.Close();
	FSpatialClientTileMirror Sentinel;
	Sentinel.LastOperation = 123;
	TestTrue(TEXT("Closed old client rejects access without publishing stale data"),
		ClosedClient->ReadTileMirror(ClosedTile, Sentinel).Status == ESpatialClientStatus::Closed && Sentinel.LastOperation == 123);
	TestTrue(TEXT("Cancelled generation preserves last complete display"), Controller.GetPreview().GetResult().get() == Prior.get());
	World.Stop();
	TestTrue(TEXT("Closing during held native work never requires world pumping"), !Probe.bDestroyedWithPending && !Controller.IsPending());
	ControllerOwner.reset();
	TestTrue(TEXT("Only the external reader retains the old published artifact"), Prior.IsUnique());
	auto Last = std::move(Prior);
	auto Released = Async(EAsyncExecution::Thread, [Lease = std::move(Last)]() mutable
	{
		const bool bValid = Lease && !Lease->GetBytes().empty();
		Lease.reset();
		return bValid && !IsInGameThread();
	});
	TestTrue(TEXT("Pure artifact can be read and finally released on an external thread"), Released.Get());
	TestTrue(TEXT("Closed controller releases native and pump registrations"),
		FPreviewAccess::ReadResources().Pumps == InitialResources.Pumps
		&& FPreviewAccess::ReadResources().NativeClients == InitialResources.NativeClients);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewTerrainFenceTest, "NexusAI.Spatial.WorldHost.PreviewTerrainFence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewTerrainFenceTest::RunTest(const FString&)
{
	using FFactories = FSpatialPreviewTestFactories;
	if (!FFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Terrain fencing requires isolated fake providers.")); return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Prepare exact source"), World.Start() && FFactories::Publish(Probe, FFactories::Initial))) { return false; }
	FSpatialEditorPreviewController Controller;
	FSpatialRuntimeQueryRequest Input;
	Input.Revision = FFactories::Initial;
	Input.Origin.Position = {-1, 0, 0};
	Input.Overwatch.emplace();
	Input.Overwatch->Definition.Id = 19;
	const std::array<FSpatialObservationSample, 1> Aims{{{{-2, 0, 1}, 1.0}}};
	Input.Overwatch->Samples = Aims;
	if (!TestTrue(TEXT("Begin typed preview without terrain"), Controller.BeginOverwatch(*World.GetWorld(), Input,
		{EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending)) { return false; }
	const auto Client = FPreviewAccess::GetClient(Controller);
	const auto Tile = FPreviewAccess::GetTile(Controller);
	const auto Native = FPreviewAccess::GetNativeClient(Controller);
	auto Advance = [&]()
	{
		FRuntimeAdvanceResult Out;
		if (Controller.AdvanceTicks(1, Out) != ERuntimeStatus::Ready) { return false; }
		World.Step();
		return true;
	};
	auto HasQuery = [&]() { return FPreviewAccess::GetQuery(Controller).Generation != 0; };
	FSpatialClientTileMirror Mirror;
	bool bCoverReady = false;
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && !bCoverReady; ++Step)
	{
		FSpatialUnrealClientProgress NativeProgress;
		FRuntimeWorkerObservation Observation;
		const auto Host = FPreviewAccess::GetHost(Controller);
		if (!Host || Host->TryObserve(Observation) != ERuntimeWorkerStatus::Ready) { return false; }
		(void)PumpSpatialUnrealNativeIO(Native, Observation.Runtime.Clock.Tick, NativeProgress);
		FSpatialClientProgress Progress;
		(void)Client->Pump({}, Progress);
		if (!Advance()) { return false; }
		(void)Client->Pump({}, Progress);
		bCoverReady = Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.Observation.CoverStatus == ESpatialStatus::Ready && !Mirror.Observation.bCoverBusy
			&& !Mirror.Observation.bCoverQueued;
	}
	if (!TestTrue(TEXT("Public I/O completes cover before the controller resumes query submission"), bCoverReady && !HasQuery())) { return false; }
	const FSpatialTerrainGrid Grid{-2.0, -0.5, 1.0, 3.0, 3, 1};
	const std::array<FSpatialTerrainSample, 3> Heights{{{0.36, true}, {0.6, true}, {0.36, true}}};
	const auto First = Controller.TryQueueTerrain(Grid, Heights);
	if (!TestTrue(TEXT("Late terrain mutation is accepted"), First.Status == ESpatialClientStatus::Queued)) { return false; }
	(void)Controller.Pump();
	(void)Controller.Pump();
	if (!TestTrue(TEXT("Sending terrain without an owner step cannot batch an early query behind its enqueue"), !HasQuery())) { return false; }
	bool bTerrainReady = false;
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && !bTerrainReady; ++Step)
	{
		if (!Advance()) { return false; }
		FSpatialClientProgress Progress;
		(void)Client->Pump({}, Progress);
		bTerrainReady = Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.LastOperation == First.Operation && Mirror.LastResult.Status == ESpatialClientStatus::Ready
			&& Mirror.Observation.TerrainRevision == Input.Revision
			&& Mirror.Observation.TerrainStatus == ESpatialStatus::Ready && !Mirror.Observation.bTerrainQueued;
	}
	if (!TestTrue(TEXT("First terrain completes while the controller has not submitted a query"), bTerrainReady && !HasQuery())) { return false; }
	// Canonical terrain is immutable for a full source revision; identical bytes exercise a fresh mutation fence.
	const auto Replacement = Controller.TryQueueTerrain(Grid, Heights);
	if (!TestTrue(TEXT("Identical same-revision terrain receives a distinct operation"), Replacement.Status == ESpatialClientStatus::Queued
		&& Replacement.Operation > First.Operation)) { return false; }
	TestTrue(TEXT("Rejected terrain does not replace the accepted operation fence"),
		Controller.TryQueueTerrain({}, {}).Status == ESpatialClientStatus::InvalidInput);
	(void)Controller.Pump();
	(void)Controller.Pump();
	if (!TestTrue(TEXT("Cached ready terrain cannot bypass the replacement acknowledgement"), !HasQuery())) { return false; }
	bool bAcknowledged = false;
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && !bAcknowledged; ++Step)
	{
		if (!Advance()) { return false; }
		FSpatialClientProgress Progress;
		(void)Client->Pump({}, Progress);
		bAcknowledged = Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.LastOperation == Replacement.Operation;
	}
	if (!TestTrue(TEXT("Matching replacement mutation is acknowledged successfully"), bAcknowledged
		&& Mirror.LastResult.Status == ESpatialClientStatus::Ready)) { return false; }
	(void)Controller.Pump();
	(void)Controller.Pump();
	if (!TestTrue(TEXT("Acknowledgement alone cannot substitute for a fresh completed owner observation"), !HasQuery())) { return false; }
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller.IsPending(); ++Step)
	{
		if (!Advance()) { return false; }
		(void)Controller.Pump();
	}
	FSpatialQueryArtifactView View;
	const auto Artifact = Controller.GetPreview().GetResult();
	return TestTrue(TEXT("Dependent typed query completes against the exact newly acknowledged terrain source"),
		Artifact && Artifact->GetQueryView(View) && View.Revision == Input.Revision && View.TerrainRevision == Input.Revision
		&& (Controller.GetStatus() == ESpatialStatus::Ready || Controller.GetStatus() == ESpatialStatus::Empty));
}
namespace
{
struct FPreviewMutateOnCreate
{
	FSpatialRuntimeQueryRequest* Input = nullptr;
	FSpatialWorldProbe* Probe = nullptr;
	std::array<FSpatialObservationSample, 2>* Samples = nullptr;
	std::array<FSpatialCoverKey, 1>* Excluded = nullptr;
	bool bCalled = false;
	static void Mutate(void* Context) noexcept
	{
		auto& Self = *static_cast<FPreviewMutateOnCreate*>(Context);
		Self.Probe->OnNavCreate = nullptr;
		Self.bCalled = true;
		Self.Input->Revision = FSpatialPreviewTestFactories::Updated;
		Self.Input->Origin.Position = {100, 100, 100};
		Self.Input->Overwatch->Definition.Id = 999;
		(*Self.Samples)[0] = {{100, 100, 100}, 9.0};
		(*Self.Excluded)[0] = {1, 1};
		Self.Input->Overwatch->Samples = {};
		Self.Input->Excluded = {};
	}
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewInputReentryTest, "NexusAI.Spatial.WorldHost.PreviewInputReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewInputReentryTest::RunTest(const FString&)
{
	using FFactories = FSpatialPreviewTestFactories;
	if (!FFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Preview input reentry requires isolated fake providers.")); return true; }
	FSpatialWorldProbe Probe;
	FFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Prepare only the captured source revision"), World.Start() && FFactories::Publish(Probe, FFactories::Initial))) { return false; }
	FSpatialEditorPreviewController Controller;
	FSpatialRuntimeQueryRequest Input;
	Input.Revision = FFactories::Initial;
	Input.Origin.Position = {-1, 0, 0};
	Input.Overwatch.emplace();
	Input.Overwatch->Definition.Id = 17;
	Input.Overwatch->Definition.Radius = 3.0;
	Input.Overwatch->Definition.EyeHeight = 1.0;
	std::array<FSpatialObservationSample, 2> Samples{{{{-2, 0, 1}, 1.0}, {{-2, 0.25, 1}, 2.0}}};
	const auto CapturedSamples = Samples;
	const FSpatialTerrainGrid TerrainGrid{-2.0, -0.5, 1.0, 3.0, 3, 1};
	const std::array<FSpatialTerrainSample, 3> TerrainSamples{{{0.36, true}, {0.6, true}, {0.36, true}}};
	std::array<FSpatialCoverKey, 1> Excluded{{{999, 1}}};
	Input.Overwatch->Samples = Samples;
	Input.Excluded = Excluded;
	FPreviewMutateOnCreate Callback{&Input, &Probe, &Samples, &Excluded};
	Probe.OnNavCreate = &FPreviewMutateOnCreate::Mutate;
	Probe.CallbackContext = &Callback;
	if (!TestTrue(TEXT("Typed preparation uses copied source and origin across a reentrant native factory"),
		Controller.BeginOverwatch(*World.GetWorld(), Input, {EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending
		&& Callback.bCalled && Input.Revision == FFactories::Updated
		&& FPreviewAccess::GetRevision(Controller) == FFactories::Initial)) { return false; }
	if (!TestTrue(TEXT("Captured typed request receives a genuine owned terrain input"),
		Controller.TryQueueTerrain(TerrainGrid, TerrainSamples).Status == ESpatialClientStatus::Queued)) { return false; }
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller.IsPending(); ++Step)
	{
		(void)Controller.Pump();
		FRuntimeAdvanceResult Out;
		if (Controller.AdvanceTicks(1, Out) != ERuntimeStatus::Ready) { return false; }
		World.Step();
		(void)Controller.Pump();
	}
	FSpatialQueryArtifactView View;
	const auto Artifact = Controller.GetPreview().GetResult();
	const bool bDecoded = Artifact && Artifact->GetQueryView(View);
	const bool bCaptured = bDecoded && View.Revision == FFactories::Initial && View.DefinitionId == 17 && !View.Rows.empty();
	if (!bCaptured)
	{
		const auto Host = FPreviewAccess::GetHost(Controller);
		const auto Client = FPreviewAccess::GetClient(Controller);
		FRuntimeWorkerObservation Observation;
		const auto HostRead = Host ? Host->TryObserve(Observation) : ERuntimeWorkerStatus::NotStarted;
		const auto Token = FPreviewAccess::GetQuery(Controller);
		FSpatialClientQueryMirror Mirror;
		const auto QueryRead = Client ? Client->ReadQueryMirror(Token, Mirror) : FSpatialClientResult{ESpatialClientStatus::Closed};
		AddInfo(FString::Printf(TEXT("InputReentryDiag controller=%u pending=%d sessionPending=%d artifact=%d decoded=%d hostRead=%u tick=%llu queryRead=%u submitted=%d status=%u lastClient=%u lastRuntime=%u lastSpatial=%u resultReady=%d rows=%llu candidates=%llu def=%llu rev=%llu/%llu/%llu generated=%llu nav=%llu projections=%llu rays=%llu"),
			static_cast<unsigned>(Controller.GetStatus()), Controller.IsPending(), Controller.GetPreview().IsPending(), static_cast<bool>(Artifact), bDecoded,
			static_cast<unsigned>(HostRead), static_cast<uint64>(Observation.Runtime.Clock.Tick), static_cast<unsigned>(QueryRead.Status), Mirror.bSubmitted,
			static_cast<unsigned>(Mirror.Observation.Status), static_cast<unsigned>(Mirror.LastResult.Status),
			static_cast<unsigned>(Mirror.LastResult.Server.Status), static_cast<unsigned>(Mirror.LastResult.Server.Spatial), Mirror.bResultReady,
			static_cast<uint64>(View.Rows.size()), static_cast<uint64>(View.Candidates.size()), static_cast<uint64>(View.DefinitionId),
			static_cast<uint64>(View.Revision.Tile), static_cast<uint64>(View.Revision.Navigation), static_cast<uint64>(View.Revision.Collision),
			static_cast<uint64>(View.Stats.Generated), static_cast<uint64>(View.Stats.NavQualified), static_cast<uint64>(View.Stats.Projections),
			static_cast<uint64>(View.Stats.RaysSubmitted)));
		for (const auto& Candidate : View.Candidates)
		{
			AddInfo(FString::Printf(TEXT("InputReentryDiag candidate=%llu/%u disposition=%u visible=%f polygon=%llu"),
				static_cast<uint64>(Candidate.Key.Point.Edge), Candidate.Key.Point.Sample, static_cast<unsigned>(Candidate.Disposition),
				Candidate.VisibleFraction, static_cast<uint64>(Candidate.Location.Polygon)));
		}
	}
	if (!TestTrue(TEXT("Captured typed definition and full source reach the completed artifact"), bCaptured)) { return false; }
	std::size_t AimCount = 0;
	bool bCapturedOrigin = false, bCapturedAims = true;
	for (const auto& Draw : Controller.GetPreview().GetDrawRecords())
	{
		if (Draw.Kind == ESpatialPreviewDrawKind::Origin) { bCapturedOrigin = Draw.Start == FVector(-100, 0, 0); }
		if (Draw.Kind == ESpatialPreviewDrawKind::Target)
		{
			if (AimCount >= CapturedSamples.size()) { bCapturedAims = false; continue; }
			const auto& Aim = CapturedSamples[AimCount++].Aim;
			bCapturedAims &= Draw.Start == FVector(Aim.X * 100.0, Aim.Y * 100.0, Aim.Z * 100.0);
		}
	}
	bool bExcludedMutationApplied = false;
	for (const auto& Candidate : View.Candidates) { bExcludedMutationApplied |= Candidate.Disposition == ESpatialQueryDisposition::Excluded; }
	return TestTrue(TEXT("Caller scalar and nested span mutations never alter captured query inputs"),
		bCapturedOrigin && bCapturedAims && AimCount == CapturedSamples.size() && !bExcludedMutationApplied);
}
namespace
{
struct FPreviewCloseOnProject
{
	FSpatialEditorPreviewController* Controller = nullptr;
	FSpatialWorldProbe* Probe = nullptr;
	bool bCalled = false;
	static void Close(void* Context) noexcept
	{
		auto& Self = *static_cast<FPreviewCloseOnProject*>(Context);
		Self.Probe->OnProject = nullptr;
		Self.bCalled = true;
		Self.Controller->Close();
	}
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewReentrantCloseTest, "NexusAI.Spatial.WorldHost.PreviewCloseReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewReentrantCloseTest::RunTest(const FString&)
{
	if (!FSpatialPreviewTestFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Preview close reentry requires isolated fake providers.")); return true; }
	FSpatialWorldProbe Probe;
	FSpatialPreviewTestFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!World.Start() || !FSpatialPreviewTestFactories::Publish(Probe, FSpatialPreviewTestFactories::Initial)) { return false; }
	FSpatialEditorPreviewController Controller;
	FSpatialRuntimeQueryRequest Input;
	Input.Revision = FSpatialPreviewTestFactories::Initial;
	Input.Definition.Id = 81; Input.Origin.Position = {-1, 0, 0}; Input.Target = {2, 0, 0.65};
	FSpatialCookedQueryLease Definition;
	if (FSpatialCookedQuery::Cook(Input.Definition, Definition) != ESpatialStatus::Ready) { return false; }
	FPreviewCloseOnProject Callback{&Controller, &Probe};
	Probe.OnProject = &FPreviewCloseOnProject::Close; Probe.CallbackContext = &Callback;
	if (!TestTrue(TEXT("Start native reentry candidate"), Controller.Begin(*World.GetWorld(), Definition, Input,
		{EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending)) { return false; }
	for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller.IsPending(); ++Step)
	{
		(void)Controller.Pump();
		if (!Controller.IsPending()) { break; }
		FRuntimeAdvanceResult Out;
		if (Controller.AdvanceTicks(1, Out) != ERuntimeStatus::Ready) { return false; }
		World.Step();
	}
	return TestTrue(TEXT("External native call can close preview without destroying its active stack state"),
		Callback.bCalled && !Controller.IsPending() && !Controller.GetPreview().GetResult() && !Probe.bDetachedInsidePump);
}
namespace
{
enum class EPreviewRerunClose { Controller, Actor, DeleteController };
struct FPreviewRerunShutdownControl
{
	EPreviewRerunClose Mode = EPreviewRerunClose::Controller;
	FSpatialEditorPreviewController* Controller = nullptr;
	ANexusSpatialQueryPreview* Actor = nullptr;
	RuntimeSupport::TUnique<FSpatialEditorPreviewController>* Owner = nullptr;
	bool bArmed = false, bCalled = false;
	void Invoke()
	{
		if (!bArmed) { return; }
		bArmed = false; bCalled = true;
		switch (Mode)
		{
		case EPreviewRerunClose::Controller: Controller->Close(); break;
		case EPreviewRerunClose::Actor: (void)Actor->Destroy(); break;
		case EPreviewRerunClose::DeleteController: Owner->reset(); break;
		}
	}
};
class FPreviewRerunPhysicsProvider final : public INexusSpatialPhysicsProvider
{
public:
	FPreviewRerunPhysicsProvider(RuntimeSupport::TShared<INexusSpatialPhysicsProvider> InBackend,
		FPreviewRerunShutdownControl& InControl, bool bInTriggers) noexcept
		: Backend(std::move(InBackend)), Control(InControl), bTriggers(bInTriggers) {}
	ESpatialStatus SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Revision) noexcept override
	{ return Backend->SetTileRevision(Key, Revision); }
	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override
	{ return Backend->SubmitRays(Batch, Out); }
	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Out) noexcept override
	{ return Backend->PollRays(Ticket, Out); }
	void RequestCancel(FSpatialTicket Ticket) noexcept override { Backend->RequestCancel(Ticket); }
	void Pump() noexcept override { Backend->Pump(); }
	void BeginShutdown() noexcept override
	{
		if (bShutdown) { return; }
		bShutdown = true;
		Backend->BeginShutdown();
		if (bTriggers) { Control.Invoke(); }
	}
private:
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Backend;
	FPreviewRerunShutdownControl& Control;
	bool bTriggers = false, bShutdown = false;
};
class FPreviewRerunPhysicsFactory final : public INexusSpatialPhysicsFactory
{
public:
	FPreviewRerunPhysicsFactory(FSpatialWorldProbe& Probe, FPreviewRerunShutdownControl& InControl)
		: Backend(Probe), Control(InControl) {}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept override
	{
		RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Provider;
		const auto Created = Backend.Create(World, Provider);
		if (Created != ESpatialStatus::Ready) { return Created; }
		auto Wrapper = RuntimeSupport::TryMakeShared<FPreviewRerunPhysicsProvider>(std::move(Provider), Control, Creations++ == 0);
		if (!Wrapper) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Wrapper);
		return ESpatialStatus::Ready;
	}
private:
	FSpatialTestPhysicsFactory Backend;
	FPreviewRerunShutdownControl& Control;
	std::size_t Creations = 0;
};
class FPreviewRerunFactories
{
public:
	FPreviewRerunFactories(FSpatialWorldProbe& Probe, FPreviewRerunShutdownControl& Control)
		: Nav(Probe), Physics(Probe, Control)
	{
		auto& Registry = IModularFeatures::Get();
		Registry.RegisterModularFeature(Nav.GetFeatureName(), &Nav);
		Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	}
	~FPreviewRerunFactories()
	{
		auto& Registry = IModularFeatures::Get();
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.UnregisterModularFeature(Nav.GetFeatureName(), &Nav);
	}
private:
	FSpatialTestNavFactory Nav;
	FPreviewRerunPhysicsFactory Physics;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPreviewRerunTeardownTest, "NexusAI.Spatial.WorldHost.PreviewRerunTeardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialEditorPreviewRerunTeardownTest::RunTest(const FString&)
{
	using FFactories = FSpatialPreviewTestFactories;
	if (!FFactories::IsIsolated()) { AddInfo(TEXT("SKIPPED: Preview rerun teardown requires isolated fake providers.")); return true; }
	for (auto Mode : {EPreviewRerunClose::Controller, EPreviewRerunClose::Actor, EPreviewRerunClose::DeleteController})
	{
		FSpatialWorldProbe Probe;
		FPreviewRerunShutdownControl Callback;
		Callback.Mode = Mode;
		FPreviewRerunFactories Factories(Probe, Callback);
		FSpatialWorldFixture World;
		if (!TestTrue(TEXT("Create rerun native owner and source"), World.Start(EWorldType::Editor)
			&& FFactories::Publish(Probe, FFactories::Initial))) { return false; }
		const auto Baseline = FPreviewAccess::ReadResources();
		RuntimeSupport::TUnique<FSpatialEditorPreviewController> Owner;
		TStrongObjectPtr<ANexusSpatialQueryPreview> Actor;
		if (Mode == EPreviewRerunClose::Actor)
		{
			Actor.Reset(World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>());
			if (!Actor.IsValid()) { return false; }
			Callback.Actor = Actor.Get();
			Callback.Controller = &FPreviewAccess::GetController(*Actor);
		}
		else
		{
			Owner = RuntimeSupport::TryMakeUnique<FSpatialEditorPreviewController>();
			if (!Owner) { return false; }
			Callback.Controller = Owner.get();
			Callback.Owner = &Owner;
		}
		auto* Controller = Callback.Controller;
		FSpatialRuntimeQueryRequest Input;
		Input.Revision = FFactories::Initial; Input.Definition.Id = 81;
		Input.Origin.Position = {-1, 0, 0}; Input.Target = {2, 0, 0.65};
		FSpatialCookedQueryLease Definition;
		if (FSpatialCookedQuery::Cook(Input.Definition, Definition) != ESpatialStatus::Ready) { return false; }
		if (!TestTrue(TEXT("First session starts before teardown reentry is armed"),
			Controller->Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual}) == ESpatialStatus::Pending)) { return false; }
		for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller->IsPending(); ++Step)
		{
			(void)Controller->Pump();
			FRuntimeAdvanceResult Out;
			if (Controller->AdvanceTicks(1, Out) != ERuntimeStatus::Ready) { return false; }
			World.Step();
			(void)Controller->Pump();
		}
		const auto Prior = Controller->GetPreview().GetResult();
		if (!TestTrue(TEXT("First session completes and retains its publication"), Controller->GetStatus() == ESpatialStatus::Ready && Prior)) { return false; }
		const auto PreviousHost = FPreviewAccess::GetHost(*Controller);
		Callback.bArmed = true;
		const auto Rerun = Controller->Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual});
		FRuntimeWorkerObservation Stopped;
		TestTrue(TEXT("Old native shutdown reentry cancels candidate before publication and keeps old owner alive until joined"),
			Callback.bCalled && Rerun == ESpatialStatus::Cancelled
			&& PreviousHost->TryObserve(Stopped) == ERuntimeWorkerStatus::Ready && Stopped.bJoined
			&& FPreviewAccess::ReadResources() == Baseline && !Prior->GetBytes().empty());
		if (Mode == EPreviewRerunClose::DeleteController) { TestFalse(TEXT("Deleted controller is never accessed or reopened"), static_cast<bool>(Owner)); }
		else
		{
			TestTrue(TEXT("Close or DestroyActor prevents reopening and preserves old display"),
				!Controller->IsPending() && Controller->GetPreview().GetResult().get() == Prior.get());
		}
		World.Stop();
	}
	return true;
}
}
#endif
