#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
#include "SpatialNativeFactoryLookup.h"
#include "SpatialNativeOverwatchFixture.h"
#include "SpatialPreviewClientTestDriver.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/SpatialEditorPreviewController.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "UObject/StrongObjectPtr.h"
#include "HAL/PlatformTime.h"
#include "Components/BoxComponent.h"
#include "Misc/AutomationTest.h"

namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
using namespace Editor;
namespace
{
void NativeOverwatchPreviewDiagnostics(FAutomationTestBase& Test, const TCHAR* Label, const FSpatialEditorPreviewController& Controller)
{
	using FAccess = Editor::Tests::FSpatialEditorPreviewTestAccess;
	const auto Host = FAccess::GetHost(Controller);
	const auto Client = FAccess::GetClient(Controller);
	const auto Artifact = Controller.GetPreview().GetResult();
	const auto Query = FAccess::GetQuery(Controller);
	Test.AddInfo(FString::Printf(TEXT("PreviewDiag %s controller=%u pending=%d sessionPending=%d artifact=%d queryToken=%llu/%llu/%u"),
		Label, static_cast<unsigned>(Controller.GetStatus()), Controller.IsPending(), Controller.GetPreview().IsPending(), static_cast<bool>(Artifact),
		static_cast<uint64>(Query.Session), static_cast<uint64>(Query.Generation), Query.Slot));
	if (Host)
	{
		FRuntimeWorkerObservation Observation;
		const auto Read = Host->TryObserve(Observation);
		Test.AddInfo(FString::Printf(TEXT("PreviewDiag %s hostRead=%u hostStatus=%u lifecycle=%u tick=%llu joined=%d admission=%llu/%llu/%llu pending=%u streams=%u transportFailures=%llu replayMismatches=%llu"),
			Label, static_cast<unsigned>(Read), static_cast<unsigned>(Observation.Status), static_cast<unsigned>(Observation.Runtime.Lifecycle),
			static_cast<uint64>(Observation.Runtime.Clock.Tick), Observation.bJoined,
			static_cast<uint64>(Observation.Runtime.Admission.Intake), static_cast<uint64>(Observation.Runtime.Admission.StageAdmissions),
			static_cast<uint64>(Observation.Runtime.Admission.Terminals), Observation.Runtime.Admission.Pending, Observation.Runtime.Admission.AttachedStreams,
			static_cast<uint64>(Observation.Runtime.Admission.TransportFailures), static_cast<uint64>(Observation.Runtime.Admission.ReplayMismatches)));
		FStageObservation Stage;
		const auto StageRead = Host->ReadStageObservation(SpatialStageId, Stage);
		const auto& Frame = Observation.Runtime.Spatial;
		Test.AddInfo(FString::Printf(TEXT("PreviewDiag %s stageRead=%u stageStatus=%u stageTick=%llu executes=%llu failures=%llu frameTick=%llu tiles=%u proj=%u rays=%u coverPubs=%u terrainPubs=%u credits=%u tombstones=%u stale=%u dispatchFailures=%u"),
			Label, static_cast<unsigned>(StageRead), static_cast<unsigned>(Stage.LastStatus), static_cast<uint64>(Stage.LastTick),
			static_cast<uint64>(Stage.ExecutionCount), static_cast<uint64>(Stage.FailureCount), static_cast<uint64>(Frame.Tick),
			Frame.Tiles, Frame.Projections, Frame.Rays, Frame.CoverPublications, Frame.TerrainPublications,
			Frame.Credits, Frame.Tombstones, Frame.StaleResults, Frame.DispatchFailures));
	}
	if (Client)
	{
		FSpatialClientQueryMirror QueryMirror;
		const auto QueryRead = Client->ReadQueryMirror(Query, QueryMirror);
		const auto& QueryValue = QueryMirror.Observation;
		Test.AddInfo(FString::Printf(TEXT("PreviewDiag %s queryRead=%u submitted=%d releasing=%d resultReady=%d incarnation=%llu sequence=%llu status=%u accepted=%llu expiry=%llu tick=%llu revision=%llu/%llu:%llu/%llu/%llu definition=%llu/%llu lastClient=%u lastRuntime=%u lastSpatial=%u lastProvider=%u outcome=%u operation=%llu"),
			Label, static_cast<unsigned>(QueryRead.Status), QueryMirror.bSubmitted, QueryMirror.bReleasing, QueryMirror.bResultReady,
			static_cast<uint64>(QueryValue.Incarnation), static_cast<uint64>(QueryValue.Sequence), static_cast<unsigned>(QueryValue.Status),
			static_cast<uint64>(QueryValue.AcceptedTick), static_cast<uint64>(QueryValue.ExpiryTick), static_cast<uint64>(QueryValue.Tick),
			static_cast<uint64>(QueryValue.Revision.Key.World), static_cast<uint64>(QueryValue.Revision.Key.Tile),
			static_cast<uint64>(QueryValue.Revision.Tile), static_cast<uint64>(QueryValue.Revision.Navigation), static_cast<uint64>(QueryValue.Revision.Collision),
			static_cast<uint64>(QueryValue.DefinitionId), static_cast<uint64>(QueryValue.DefinitionRevision),
			static_cast<unsigned>(QueryMirror.LastResult.Status), static_cast<unsigned>(QueryMirror.LastResult.Server.Status),
			static_cast<unsigned>(QueryMirror.LastResult.Server.Spatial), static_cast<unsigned>(QueryMirror.LastResult.Server.Provider),
			static_cast<unsigned>(QueryMirror.LastResult.Outcome), static_cast<uint64>(QueryMirror.LastOperation)));
		FSpatialClientTileMirror Mirror;
		const auto Read = Client->ReadTileMirror(FAccess::GetTile(Controller), Mirror);
		const auto& Value = Mirror.Observation;
		Test.AddInfo(FString::Printf(TEXT("PreviewDiag %s tileRead=%u registered=%d retiring=%d tick=%llu incarnation=%llu requested=%llu/%llu:%llu/%llu/%llu cover=%llu/%llu/%llu terrain=%llu/%llu/%llu coverStatus=%u terrainStatus=%u provider=%u queued=%d busy=%d terrainQueued=%d lastClient=%u lastRuntime=%u lastSpatial=%u lastProvider=%u outcome=%u operation=%llu"),
			Label, static_cast<unsigned>(Read.Status), Mirror.bRegistered, Mirror.bRetiring, static_cast<uint64>(Value.Tick), static_cast<uint64>(Value.Incarnation),
			static_cast<uint64>(Value.Requested.Key.World), static_cast<uint64>(Value.Requested.Key.Tile),
			static_cast<uint64>(Value.Requested.Tile), static_cast<uint64>(Value.Requested.Navigation), static_cast<uint64>(Value.Requested.Collision),
			static_cast<uint64>(Value.CoverRevision.Tile), static_cast<uint64>(Value.CoverRevision.Navigation), static_cast<uint64>(Value.CoverRevision.Collision),
			static_cast<uint64>(Value.TerrainRevision.Tile), static_cast<uint64>(Value.TerrainRevision.Navigation), static_cast<uint64>(Value.TerrainRevision.Collision),
			static_cast<unsigned>(Value.CoverStatus), static_cast<unsigned>(Value.TerrainStatus), static_cast<unsigned>(Value.LastProviderStatus),
			Value.bCoverQueued, Value.bCoverBusy, Value.bTerrainQueued, static_cast<unsigned>(Mirror.LastResult.Status),
			static_cast<unsigned>(Mirror.LastResult.Server.Status), static_cast<unsigned>(Mirror.LastResult.Server.Spatial),
			static_cast<unsigned>(Mirror.LastResult.Server.Provider), static_cast<unsigned>(Mirror.LastResult.Outcome), static_cast<uint64>(Mirror.LastOperation)));
	}
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeOverwatchPreviewTest, "NexusAI.Spatial.Native.OverwatchPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
class FSpatialNativeOverwatchActors final : public IAutomationLatentCommand
{
public:
	FSpatialNativeOverwatchActors(FAutomationTestBase& InTest, RuntimeSupport::TUnique<FSpatialNativeWorld> InWorld,
		FSpatialClientArtifactLease InExpected)
		: Test(InTest), World(std::move(InWorld)), Expected(std::move(InExpected)) {}
	bool Update() override
	{
		using FFixture = FSpatialNativeOverwatchFixture;
		if (!bStarted)
		{
			bStarted = true;
			Deadline = FPlatformTime::Seconds() + 30.0;
			const FVector Origin(FFixture::Origin.X * 100.0, FFixture::Origin.Y * 100.0, FFixture::Origin.Z * 100.0);
			TerrainActor.Reset(World->GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(Origin, FRotator::ZeroRotator));
			CoverActor.Reset(World->GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(Origin, FRotator::ZeroRotator));
			if (!Test.TestTrue(TEXT("Create real Overwatch preview actors"), TerrainActor.IsValid() && CoverActor.IsValid())) { return true; }
			for (auto* Actor : {TerrainActor.Get(), CoverActor.Get()})
			{
				Test.TestTrue(TEXT("Terrain input rejects an actor without a pending preview"),
					Actor->TryQueueTerrain(FFixture::Grid, FFixture::Heights).Status == ESpatialClientStatus::Closed);
				Actor->Mode = ESpatialPreviewMode::Overwatch;
				Actor->OverwatchRadius = 25.0;
				Actor->OverwatchEyeHeight = 1.65;
				Actor->MinVisibleFraction = 0.5;
				Actor->ObservationSamples.Reset();
				for (const auto& Sample : FFixture::Samples)
				{
					auto& Out = Actor->ObservationSamples.AddDefaulted_GetRef();
					Out.Offset = FVector(Sample.Aim.X * 100.0, Sample.Aim.Y * 100.0, Sample.Aim.Z * 100.0) - Origin;
					Out.Weight = Sample.Weight;
				}
				Actor->RunPreview();
				Actor->SetActorTickEnabled(false);
			}
			auto Heights = FFixture::Heights;
			if (!Test.TestTrue(TEXT("Real actor accepts explicit owned terrain immediately after RunPreview"),
				TerrainActor->IsRunningPreview() && CoverActor->IsRunningPreview()
				&& TerrainActor->TryQueueTerrain(FFixture::Grid, Heights).Status == ESpatialClientStatus::Queued)) { return true; }
			Heights[1].Height = 100.0;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			NativeOverwatchPreviewDiagnostics(Test, TEXT("Terrain actor watchdog"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*TerrainActor));
			NativeOverwatchPreviewDiagnostics(Test, TEXT("Cover-only actor watchdog"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*CoverActor));
			Test.AddError(TEXT("Real Overwatch preview actors exceeded the bounded completion watchdog."));
			return true;
		}
		World->Step();
		if (TerrainActor->IsRunningPreview() || CoverActor->IsRunningPreview()) { return false; }
		FSpatialQueryArtifactView Actual, CoverOnly, Baseline;
		const auto TerrainResult = TerrainActor->GetPreview().GetResult();
		const auto CoverResult = CoverActor->GetPreview().GetResult();
		if (!Test.TestTrue(TEXT("Real actor with explicit terrain publishes original typed rows and source"),
			TerrainResult && TerrainResult->GetQueryView(Actual) && Expected && Expected->GetQueryView(Baseline)
			&& Actual.Revision == Baseline.Revision && Actual.TerrainRevision == Actual.Revision
			&& Actual.DefinitionRevision == Baseline.DefinitionRevision && Actual.Rows.size() == Baseline.Rows.size()
			&& !Actual.Rows.empty())) { return true; }
		for (std::size_t Index = 0; Index < Actual.Rows.size(); ++Index)
		{
			const auto& A = Actual.Rows[Index];
			const auto& B = Baseline.Rows[Index];
			Test.TestTrue(TEXT("Real actor and manual typed query retain exact rank, eye, visibility and route metrics"),
				A.Key == B.Key && A.Location.Polygon == B.Location.Polygon && A.Location.Position == B.Location.Position
				&& A.Eye == B.Eye && A.VisibleFraction == B.VisibleFraction && A.Score == B.Score
				&& A.PathCost == B.PathCost && A.PathDistance == B.PathDistance
				&& A.PathExposure == B.PathExposure && A.PathExposureCoverage == B.PathExposureCoverage);
		}
		Test.TestTrue(TEXT("Real cover-only Overwatch actor completes without inventing a terrain revision"),
			CoverResult && CoverResult->GetQueryView(CoverOnly) && CoverOnly.Revision == Actual.Revision
			&& !CoverOnly.TerrainRevision.IsValid() && !CoverOnly.Rows.empty()
			&& CoverOnly.Rows.front().Key.Source == ESpatialQuerySource::Cover);
		bool bEye = false, bMetrics = false;
		for (const auto& Draw : TerrainActor->GetPreview().GetDrawRecords())
		{
			bEye |= Draw.Kind == ESpatialPreviewDrawKind::Pose && Draw.Start != Draw.End;
		}
		for (const auto& Label : TerrainActor->GetPreview().GetLabels())
		{
			bMetrics |= Label.Text.Contains(TEXT("Visible")) && Label.Text.Contains(TEXT("Path cost"));
		}
		Test.TestTrue(TEXT("Real actor rendering retains eye and observation metrics"), bEye && bMetrics);
		World->Stop();
		Test.TestTrue(TEXT("Real actor and manual pure artifacts survive native world teardown"),
			!Expected->GetBytes().empty() && !TerrainResult->GetBytes().empty() && CoverResult && !CoverResult->GetBytes().empty());
		return true;
	}
private:
	FAutomationTestBase& Test;
	RuntimeSupport::TUnique<FSpatialNativeWorld> World;
	FSpatialClientArtifactLease Expected;
	TStrongObjectPtr<ANexusSpatialQueryPreview> TerrainActor, CoverActor;
	double Deadline = 0.0;
	bool bStarted = false;
};
bool FSpatialNativeOverwatchPreviewTest::RunTest(const FString&)
{
	using FFixture = FSpatialNativeOverwatchFixture;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>() || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Enabled native Overwatch gate requires both companion factories.")); return false; }
		AddInfo(TEXT("SKIPPED: native Overwatch preview requires navigation and physics companion plugins."));
		return true;
	}
	auto WorldOwner = RuntimeSupport::TryMakeUnique<FSpatialNativeWorld>();
	if (!TestTrue(TEXT("Allocate native preview world owner"), static_cast<bool>(WorldOwner))) { return false; }
	auto& World = *WorldOwner;
	if (!TestTrue(TEXT("Create actual procedural ridge, wall and navigation world"), World.StartOverwatch(EWorldType::Editor))) { return false; }
	AActor* Blocker = World.GetWorld()->SpawnActor<AActor>();
	UBoxComponent* Box = Blocker ? NewObject<UBoxComponent>(Blocker) : nullptr;
	if (!TestTrue(TEXT("Create sample-specific visibility blocker"), IsValid(Box))) { return false; }
	Blocker->SetRootComponent(Box);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Box->InitBoxExtent(FVector(25.0));
	const auto& Aim = FFixture::Samples[0].Aim;
	Box->SetWorldLocation(FVector(Aim.X * 100.0 - 30.0, Aim.Y * 100.0, Aim.Z * 100.0));
	Blocker->AddInstanceComponent(Box); Box->RegisterComponent();
	FSpatialEditorPreviewController Controller;
	FSpatialRuntimeQueryRequest Input;
	Input.Origin.Position = FFixture::Origin;
	Input.Target = FFixture::Samples[1].Aim;
	Input.Definition.Id = 612; Input.Definition.Radius = 2.0; Input.Definition.ResultLimit = 1;
	auto Begin = [&](bool bOverwatch)
	{
		ESpatialStatus Status;
		if (bOverwatch) { Status = Controller.BeginOverwatch(*World.GetWorld(), Input, {EUnrealRuntimeHostMode::Manual}); }
		else
		{
			FSpatialCookedQueryLease Definition;
			if (FSpatialCookedQuery::Cook(Input.Definition, Definition) != ESpatialStatus::Ready) { return false; }
			Status = Controller.Begin(*World.GetWorld(), Definition, Input, {EUnrealRuntimeHostMode::Manual});
		}
		if (Status != ESpatialStatus::Pending)
		{
			AddInfo(FString::Printf(TEXT("PreviewDiag manual begin returned %u"), static_cast<unsigned>(Status)));
			NativeOverwatchPreviewDiagnostics(*this, TEXT("Manual begin failure"), Controller);
			return false;
		}
		return !bOverwatch || Controller.TryQueueTerrain(FFixture::Grid, FFixture::Heights).Status == ESpatialClientStatus::Queued;
	};
	auto Complete = [&]()
	{
		for (std::size_t Step = 0; Step < FSpatialPreviewClientTestDriver::MaxSteps && Controller.IsPending(); ++Step)
		{
			(void)Controller.Pump();
			FRuntimeAdvanceResult Out;
			const auto Advanced = Controller.AdvanceTicks(1, Out);
			if (Advanced != ERuntimeStatus::Ready)
			{
				AddInfo(FString::Printf(TEXT("PreviewDiag manual advance returned %u"), static_cast<unsigned>(Advanced)));
				NativeOverwatchPreviewDiagnostics(*this, TEXT("Manual advance failure"), Controller);
				return false;
			}
			World.Step();
			(void)Controller.Pump();
		}
		const bool bCompleted = Controller.GetStatus() == ESpatialStatus::Ready || Controller.GetStatus() == ESpatialStatus::Empty;
		if (!bCompleted) { NativeOverwatchPreviewDiagnostics(*this, TEXT("Manual completion failure/step limit"), Controller); }
		return bCompleted;
	};
	if (!TestTrue(TEXT("Explicit manual cover tool progresses independently of world I/O"), Begin(false) && Complete())) { return false; }
	FSpatialQueryArtifactView Cover;
	auto Artifact = Controller.GetPreview().GetResult();
	if (!TestTrue(TEXT("Cover returns the wall candidate"), Artifact && Artifact->GetQueryView(Cover)
		&& Cover.Rows.size() == 1 && Cover.Rows.front().Key.Source == ESpatialQuerySource::Cover)) { return false; }
	Input.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	if (!TestTrue(TEXT("Manual firing tool uses shared asynchronous lateral projections"), Begin(false) && Complete())) { return false; }
	FSpatialQueryArtifactView Firing;
	Artifact = Controller.GetPreview().GetResult();
	if (!TestTrue(TEXT("Firing result contains elevated pose"), Artifact && Artifact->GetQueryView(Firing)
		&& Firing.Rows.size() == 1 && Firing.Rows.front().Pose != ESpatialQueryPose::Crouch)) { return false; }
	Input.Overwatch.emplace();
	Input.Overwatch->Definition.Id = 1;
	Input.Overwatch->Definition.Radius = 25.0;
	Input.Overwatch->Definition.EyeHeight = 1.65;
	Input.Overwatch->Definition.MinVisibleFraction = 0.5;
	Input.Overwatch->Samples = FFixture::Samples;
	if (!TestTrue(TEXT("Typed Overwatch copies terrain and observations into isolated runtime"), Begin(true) && Complete())) { return false; }
	const auto Retained = Controller.GetPreview().GetResult();
	FSpatialQueryArtifactView View;
	if (!TestTrue(TEXT("Overwatch exposes reachable observations under the exact terrain revision"),
		Retained && Retained->GetQueryView(View) && !View.Rows.empty() && View.TerrainRevision == View.Revision
		&& View.Stats.RaysSubmitted > 0 && !View.Candidates.empty())) { return false; }
	bool bClear = false, bBlocked = false, bEye = false, bMetrics = false;
	std::size_t SampleCount = 0;
	for (const auto& Draw : Controller.GetPreview().GetDrawRecords())
	{
		bClear |= Draw.Kind == ESpatialPreviewDrawKind::ClearRay;
		bBlocked |= Draw.Kind == ESpatialPreviewDrawKind::BlockedRay;
		bEye |= Draw.Kind == ESpatialPreviewDrawKind::Pose && Draw.Start != Draw.End;
		SampleCount += Draw.Kind == ESpatialPreviewDrawKind::Target ? 1 : 0;
	}
	for (const auto& Label : Controller.GetPreview().GetLabels())
	{
		bMetrics |= Label.Text.Contains(TEXT("Visible")) && Label.Text.Contains(TEXT("Path cost"));
	}
	TestTrue(TEXT("Public immutable DTOs preserve captured aims, eye points, clear/blocked rays and labels"),
		bClear && bBlocked && bEye && bMetrics && SampleCount == FFixture::Samples.size());
	if (!TestTrue(TEXT("Separate gameplay manual host starts on same native world"), World.StartRuntime())) { return false; }
	FSpatialUnrealSourceAddress GameplaySource;
	const FVector CapturedOrigin(Input.Origin.Position.X * 100.0, Input.Origin.Position.Y * 100.0, Input.Origin.Position.Z * 100.0);
	if (!TestTrue(TEXT("Gameplay discovers the exact preview source before publication"),
		FindSpatialUnrealSource(World.GetNativeClientHandle(), CapturedOrigin, GameplaySource) == ESpatialStatus::Ready
		&& GameplaySource.Revision == View.Revision)) { return false; }
	FSpatialClientTileToken Tile;
	if (!TestTrue(TEXT("Gameplay independently admits same full source"), FSpatialPreviewClientTestDriver::Register(World, View.Revision, Tile))) { return false; }
	const auto Client = World.GetClientSession();
	if (!TestTrue(TEXT("Gameplay queues identical owned terrain values"),
		Client->TryQueueTerrain(Tile, View.Revision, FFixture::Grid, FFixture::Heights).Status == ESpatialClientStatus::Queued)) { return false; }
	FSpatialClientArtifactLease Terrain, PublishedCover;
	if (!TestTrue(TEXT("Gameplay completes matching tile and terrain"), FSpatialPreviewClientTestDriver::Cover(World, Tile, PublishedCover, View.Revision)
		&& FSpatialPreviewClientTestDriver::Until(World, [&]()
		{
			(void)Client->TryReadPublication(Tile, ESpatialPublication::Terrain);
			return Client->AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Terrain).Status == ESpatialClientStatus::Ready;
		}))) { return false; }
	auto DirectRequest = Input;
	DirectRequest.Revision = View.Revision;
	DirectRequest.Providers = World.GetQueryProviders();
	FSpatialClientQueryToken Query;
	FSpatialClientArtifactLease Direct;
	if (!TestTrue(TEXT("Gameplay submits typed Overwatch through public endpoint"),
		Client->TrySubmitQuery(Tile, DirectRequest, Query).Status == ESpatialClientStatus::Queued
		&& FSpatialPreviewClientTestDriver::Query(World, Query, Direct) == ESpatialStatus::Ready)) { return false; }
	FSpatialQueryArtifactView DirectView;
	if (!TestTrue(TEXT("Gameplay parity result exposes an owned query artifact"), Direct && Direct->GetQueryView(DirectView))) { return false; }
	TestTrue(TEXT("Gameplay and preview preserve exact ordered row count and definition identity"),
		DirectView.Rows.size() == View.Rows.size() && DirectView.DefinitionRevision == View.DefinitionRevision);
	for (std::size_t Index = 0; Index < std::min(View.Rows.size(), DirectView.Rows.size()); ++Index)
	{
		const auto& A = View.Rows[Index]; const auto& B = DirectView.Rows[Index];
		TestTrue(TEXT("Ordered Overwatch route, rank, visibility and eye parity"),
			A.Key == B.Key && A.Location.Polygon == B.Location.Polygon && A.Location.Position == B.Location.Position
			&& A.Eye == B.Eye && A.VisibleFraction == B.VisibleFraction && A.Score == B.Score
			&& A.PathCost == B.PathCost && A.PathDistance == B.PathDistance
			&& A.PathExposure == B.PathExposure && A.PathExposureCoverage == B.PathExposureCoverage);
	}
	(void)Client->RequestReleaseQuery(Query);
	Input.Overwatch->Definition.MinVisibleFraction = 1.0;
	if (!TestTrue(TEXT("Reentry evaluates stricter typed threshold"), Begin(true) && Complete())) { return false; }
	bool bThresholdLabel = false;
	for (const auto& Label : Controller.GetPreview().GetLabels())
	{
		bThresholdLabel |= Label.Record.Disposition == ESpatialQueryDisposition::BelowVisibility
			&& Label.Text == TEXT("Insufficient sample visibility") && Label.Record.Score < 1.0;
	}
	TestTrue(TEXT("Rejected observations retain exact visibility label"), bThresholdLabel);
	const auto Prior = Controller.GetPreview().GetResult();
	if (!TestTrue(TEXT("Queue another isolated query before cancellation"), Begin(true))) { return false; }
	Controller.Close();
	TestTrue(TEXT("Close pending query never waits for native or runtime ACK"), !Controller.IsPending() && Controller.GetPreview().GetResult().get() == Prior.get());
	if (!TestTrue(TEXT("Prior and current pure artifacts remain owned across actor handoff"),
		Prior && Retained && !Prior->GetBytes().empty() && !Retained->GetBytes().empty())) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FSpatialNativeOverwatchActors(*this, std::move(WorldOwner), Retained));
	return true;
}
}
#endif
