#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
#include "SpatialNativeFactoryLookup.h"
#include "SpatialPreviewClientTestDriver.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

namespace Nexus::Spatial::Tests
{
using namespace AIRuntime;
using namespace Editor;
namespace
{
void NativeEditorPreviewDiagnostics(FAutomationTestBase& Test, const TCHAR* Label, const FSpatialEditorPreviewController& Controller)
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeEditorPreviewTest, "NexusAI.Spatial.Native.EditorPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
class FSpatialNativePreviewRun final : public IAutomationLatentCommand
{
public:
	explicit FSpatialNativePreviewRun(FAutomationTestBase& InTest) : Test(InTest) {}
	bool Update() override;
private:
	enum class EPhase { Start, First, Rerun, Firing, Replacement };
	void Next(EPhase Value) { Phase = Value; Deadline = FPlatformTime::Seconds() + 30.0; }
	bool Start();
	bool First();
	bool Rerun();
	bool Firing();
	bool Replacement();
	FAutomationTestBase& Test;
	FSpatialNativeWorld World;
	TStrongObjectPtr<ANexusSpatialQueryPreview> Marker, Peer;
	TStrongObjectPtr<UNexusSpatialQuery> Asset;
	FSpatialCookedQueryLease Baseline, Captured;
	FSpatialClientArtifactLease Retained;
	EPhase Phase = EPhase::Start;
	double Deadline = 0.0;
	FVector CapturedOrigin = FVector::ZeroVector;
	bool bCompleted = false;
};
bool FSpatialNativeEditorPreviewTest::RunTest(const FString&)
{
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>() || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Enabled native preview gate requires navigation and physics companion factories.")); return false; }
		AddInfo(TEXT("SKIPPED: native preview fixture requires both companion plugins."));
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FSpatialNativePreviewRun(*this));
	return true;
}
bool FSpatialNativePreviewRun::Start()
{
	FIntPoint XY;
	if (!Test.TestTrue(TEXT("Create actual editor navigation and collision world"), World.Start(90.0, EWorldType::Editor) && World.FindWallTile(XY))) { return false; }
	const FVector Origin(-120, 110, 30);
	CapturedOrigin = Origin;
	Marker.Reset(World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(Origin, FRotator::ZeroRotator));
	Peer.Reset(World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(Origin, FRotator::ZeroRotator));
	Asset.Reset(NewObject<UNexusSpatialQuery>());
	if (!Test.TestTrue(TEXT("Create reflected preview markers and serialized authoring class"), Marker.IsValid() && Peer.IsValid() && Asset.IsValid())) { return false; }
	Asset->QueryId = 612; Asset->Radius = 2.0; Asset->ResultLimit = 1;
	if (Asset->RecookAuthoring() != ESpatialStatus::Ready) { return false; }
	Baseline = Asset->AcquireRevision();
	Asset->PathWeight = 0.25;
	if (Asset->CookAuthoring(Captured) != ESpatialStatus::Ready) { return false; }
	Marker->Query = Asset.Get(); Peer->Query = Asset.Get();
	Marker->RunPreview(); Peer->RunPreview();
	// TimeOnly editor frames do not tick actors; the external controller must still advance its clients.
	Marker->SetActorTickEnabled(false);
	Peer->SetActorTickEnabled(false);
	Asset->PathWeight = 0.75;
	if (!Test.TestTrue(TEXT("Two automatic isolated workers start without actor tick progression"), Marker->IsRunningPreview() && Peer->IsRunningPreview())) { return false; }
	Next(EPhase::First);
	return true;
}
bool FSpatialNativePreviewRun::First()
{
	if (Marker->IsRunningPreview() || Peer->IsRunningPreview()) { return true; }
	FSpatialQueryArtifactView View, Other;
	Retained = Marker->GetPreview().GetResult();
	const auto PeerResult = Peer->GetPreview().GetResult();
	if (!Test.TestTrue(TEXT("Automatic preview publishes captured unsaved definition"), Retained && Retained->GetQueryView(View)
		&& View.Rows.size() == 1 && View.DefinitionRevision == Captured->GetRevision()
		&& Asset->AcquireRevision().get() == Baseline.get())) { return false; }
	Test.TestTrue(TEXT("Concurrent previews own separate immutable artifacts with identical semantic output"),
		PeerResult && PeerResult.get() != Retained.get() && PeerResult->GetQueryView(Other)
		&& Other.Revision == View.Revision && Other.Rows.size() == View.Rows.size()
		&& Other.Rows[0].Key == View.Rows[0].Key && Other.Rows[0].Score == View.Rows[0].Score);
	bool bSelected = false, bRejected = false, bRay = false, bScoreLabel = false, bReasonLabel = false;
	for (const auto& Draw : Marker->GetPreview().GetDrawRecords())
	{
		bSelected |= Draw.Kind == ESpatialPreviewDrawKind::Candidate && Draw.Disposition == ESpatialQueryDisposition::Selected;
		bRejected |= Draw.Kind == ESpatialPreviewDrawKind::Candidate && Draw.Disposition != ESpatialQueryDisposition::Selected
			&& Draw.Disposition != ESpatialQueryDisposition::Ranked;
		bRay |= Draw.Kind == ESpatialPreviewDrawKind::BlockedRay;
	}
	for (const auto& Label : Marker->GetPreview().GetLabels())
	{
		bScoreLabel |= Label.Record.Disposition == ESpatialQueryDisposition::Selected && Label.Text.Contains(TEXT("score"));
		bReasonLabel |= Label.Record.Disposition != ESpatialQueryDisposition::Selected && !Label.Text.IsEmpty();
	}
	Test.TestTrue(TEXT("Public DTO rendering preserves selected/rejected candidates, actual rays and labels"),
		bSelected && bRejected && bRay && bScoreLabel && bReasonLabel
		&& View.Rays.size() + View.OmittedRays == View.Stats.RaysSubmitted);
	Peer->RunPreview();
	Peer->UnregisterAllComponents();
	Test.TestFalse(TEXT("Component teardown closes only that isolated preview"), Peer->IsRunningPreview());
	Marker->RunPreview();
	if (!Test.TestTrue(TEXT("Immediate rerun enters a fresh isolated session"), Marker->IsRunningPreview())) { return false; }
	Next(EPhase::Rerun);
	return true;
}
bool FSpatialNativePreviewRun::Rerun()
{
	if (Marker->IsRunningPreview()) { return true; }
	FSpatialQueryArtifactView View;
	const auto Result = Marker->GetPreview().GetResult();
	if (!Test.TestTrue(TEXT("Rerun uses newly captured authoring and retains prior artifact bytes"),
		Result && Result->GetQueryView(View) && View.Rows.size() == 1 && View.DefinitionRevision != Captured->GetRevision()
		&& Retained && !Retained->GetBytes().empty())) { return false; }
	if (!Test.TestTrue(TEXT("Prepare independent gameplay host for preview parity"), World.StartRuntime())) { return false; }
	FSpatialUnrealSourceAddress GameplaySource;
	if (!Test.TestTrue(TEXT("Gameplay discovers the same complete source revision at the captured preview origin"),
		FindSpatialUnrealSource(World.GetNativeClientHandle(), CapturedOrigin, GameplaySource) == ESpatialStatus::Ready
		&& GameplaySource.Revision == View.Revision)) { return false; }
	FSpatialClientTileToken Tile;
	if (!Test.TestTrue(TEXT("Gameplay publishes and registers the discovered preview source"),
		FSpatialPreviewClientTestDriver::Register(World, View.Revision, Tile))) { return false; }
	FSpatialClientArtifactLease Cover;
	if (!Test.TestTrue(TEXT("Gameplay completes cover for the exact shared source"),
		FSpatialPreviewClientTestDriver::Cover(World, Tile, Cover, View.Revision))) { return false; }
	FSpatialRuntimeQueryRequest Query;
	Query.Revision = View.Revision;
	FSpatialCookedQueryLease Current;
	if (!Test.TestTrue(TEXT("Capture gameplay parity definition without installing the authoring revision"),
		Asset->CookAuthoring(Current) == ESpatialStatus::Ready)) { return false; }
	Query.Definition = Current->GetDefinition();
	const FVector Origin = Marker->GetActorLocation();
	const FVector Target = Marker->GetActorTransform().TransformPositionNoScale(Marker->TargetOffset);
	Query.Origin.Position = {Origin.X / 100.0, Origin.Y / 100.0, Origin.Z / 100.0};
	Query.Target = {Target.X / 100.0, Target.Y / 100.0, Target.Z / 100.0};
	Query.Providers = World.GetQueryProviders();
	FSpatialClientQueryToken Ticket;
	FSpatialClientArtifactLease Direct;
	if (!Test.TestTrue(TEXT("Gameplay endpoint and isolated preview preserve ordered scoring and pose"),
		World.GetClientSession()->TrySubmitQuery(Tile, Query, Ticket).Status == ESpatialClientStatus::Queued
		&& FSpatialPreviewClientTestDriver::Query(World, Ticket, Direct) == ESpatialStatus::Ready)) { return false; }
	FSpatialQueryArtifactView DirectView;
	Test.TestTrue(TEXT("Gameplay and preview do not share mutable query state"), Direct && Direct.get() != Result.get() && Direct->GetQueryView(DirectView)
		&& DirectView.Rows.size() == View.Rows.size() && DirectView.Rows[0].Key == View.Rows[0].Key
		&& DirectView.Rows[0].Score == View.Rows[0].Score && DirectView.Rows[0].Eye == View.Rows[0].Eye);
	(void)World.GetClientSession()->RequestReleaseQuery(Ticket);
	Asset->Kind = ENexusSpatialQueryKind::FindFiringPosition;
	Marker->RunPreview();
	Next(EPhase::Firing);
	return true;
}
bool FSpatialNativePreviewRun::Firing()
{
	if (Marker->IsRunningPreview()) { return true; }
	FSpatialQueryArtifactView View;
	const auto Result = Marker->GetPreview().GetResult();
	if (!Test.TestTrue(TEXT("Firing preview preserves actual lateral projection and pose calculation"),
		Result && Result->GetQueryView(View) && View.Rows.size() == 1 && View.Rows[0].Pose != ESpatialQueryPose::Crouch)) { return false; }
	Retained = Result;
	Marker->RunPreview();
	if (!Test.TestTrue(TEXT("A pending rerun can be fenced by actual native source replacement"), Marker->IsRunningPreview() && World.ReplaceNavigation())) { return false; }
	Next(EPhase::Replacement);
	return true;
}
bool FSpatialNativePreviewRun::Replacement()
{
	if (Marker->IsRunningPreview()) { return true; }
	Test.TestTrue(TEXT("Source replacement preserves last complete preview"), Marker->GetPreview().GetResult().get() == Retained.get());
	Marker->RunPreview();
	Test.TestTrue(TEXT("Destroying an active marker closes local ownership without provider ACK"), Marker->IsRunningPreview() && Marker->Destroy());
	Marker.Reset(); Peer.Reset();
	World.Stop();
	Test.TestTrue(TEXT("Completed pure artifact survives actor/provider/world teardown"), Retained && !Retained->GetBytes().empty());
	bCompleted = true;
	return false;
}
bool FSpatialNativePreviewRun::Update()
{
	if (Phase == EPhase::Start)
	{
		if (!Start())
		{
			if (Marker.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Marker start failure"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Marker)); }
			if (Peer.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Peer start failure"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Peer)); }
			return true;
		}
		return false;
	}
	if (FPlatformTime::Seconds() > Deadline)
	{
		if (Marker.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Marker watchdog"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Marker)); }
		if (Peer.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Peer watchdog"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Peer)); }
		Test.AddError(FString::Printf(TEXT("Native isolated preview watchdog expired in phase %u; marker status %s."),
			static_cast<unsigned>(Phase), Marker.IsValid() ? *Marker->PreviewStatus : TEXT("closed")));
		return true;
	}
	World.Step();
	bool bContinue = false;
	switch (Phase)
	{
	case EPhase::First: bContinue = First(); break;
	case EPhase::Rerun: bContinue = Rerun(); break;
	case EPhase::Firing: bContinue = Firing(); break;
	case EPhase::Replacement: bContinue = Replacement(); break;
	default: break;
	}
	if (!bContinue && !bCompleted)
	{
		if (Marker.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Marker phase failure"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Marker)); }
		if (Peer.IsValid()) { NativeEditorPreviewDiagnostics(Test, TEXT("Peer phase failure"), Editor::Tests::FSpatialEditorPreviewTestAccess::GetController(*Peer)); }
		Test.AddError(TEXT("Native isolated preview operation failed."));
	}
	return !bContinue;
}
}
#endif
