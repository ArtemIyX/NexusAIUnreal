#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "CoreGlobals.h"
#include "Misc/AutomationTest.h"

namespace Nexus::Spatial::Tests
{
using namespace Nexus::Spatial::Editor;

class FSpatialNativePreviewSteps
{
public:
	[[nodiscard]] static bool ReadyTile(FSpatialNativeWorld& World, const FSpatialTileKey& Key, FSpatialTileHandle& Tile,
		FSpatialRevision& Revision);
	[[nodiscard]] static bool WaitForRuntime(FSpatialNativeWorld& World, const FSpatialWorldQueryTicket& Ticket,
		FSpatialQueryResult& Out);

	static constexpr int32 TickLimit = 160;
};


bool FSpatialNativePreviewSteps::ReadyTile(FSpatialNativeWorld& World, const FSpatialTileKey& Key, FSpatialTileHandle& Tile,
	FSpatialRevision& Revision)
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	if (Host.RegisterEditorPreviewTile(Key, Tile) != ESpatialStatus::Ready)
	{
		return false;
	}
	Revision = {Key, Tile.Generation, 1, 1};
	if (Host.RequestTile(Tile, Revision) != ESpatialStatus::Pending)
	{
		return false;
	}
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		World.Step();
		FSpatialTileObservation Observation;
		if (Host.ObserveTile(Tile, Observation) != ESpatialStatus::Ready)
		{
			return false;
		}
		if (Observation.Status != ESpatialStatus::Pending)
		{
			return Observation.Status == ESpatialStatus::Ready && Observation.Active;
		}
	}
	return false;
}

bool FSpatialNativePreviewSteps::WaitForRuntime(FSpatialNativeWorld& World, const FSpatialWorldQueryTicket& Ticket,
	FSpatialQueryResult& Out)
{
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		const ESpatialStatus Status = World.GetHost()->PollQuery(Ticket, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status == ESpatialStatus::Ready;
		}
		World.Step();
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeEditorPreviewTest, "NexusAI.Spatial.Native.EditorPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FSpatialNativePreviewRun final : public IAutomationLatentCommand
{
public:
	explicit FSpatialNativePreviewRun(FAutomationTestBase& InTest) : Test(InTest) {}
	bool Update() override;

private:
	enum class EPhase : uint8
	{
		Start,
		FirstPreview,
		Rerun,
		Firing,
		QueueReplacement,
		Replacement
	};

	void SetPhase(EPhase Next);
	void ReportTimeout();
	[[nodiscard]] bool Start();
	[[nodiscard]] bool CheckFirstPreview();
	[[nodiscard]] bool CheckRerun();
	[[nodiscard]] bool CheckFiringPreview();
	[[nodiscard]] bool ReplaceNavigation();
	[[nodiscard]] bool CheckReplacement();

	using FSteps = FSpatialNativePreviewSteps;
	FAutomationTestBase& Test;
	FSpatialNativeWorld World;
	ANexusSpatialQueryPreview* Marker = nullptr;
	ANexusSpatialQueryPreview* Peer = nullptr;
	UNexusSpatialQuery* Asset = nullptr;
	FSpatialTileKey Key;
	FSpatialCookedQueryLease Baseline;
	FSpatialCookedQueryLease Captured;
	FSpatialQueryResult First;
	std::uint64_t LastGood = 0;
	uint64 LastTickedFrame = MAX_uint64;
	int32 PhaseTicks = 0;
	EPhase Phase = EPhase::Start;
};

bool FSpatialNativeEditorPreviewTest::RunTest(const FString&)
{
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the native editor preview fixture."));
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FSpatialNativePreviewRun(*this));
	return true;
}

bool FSpatialNativePreviewRun::Update()
{
	if (LastTickedFrame == GFrameCounter)
	{
		return false;
	}
	LastTickedFrame = GFrameCounter;
	if (Phase == EPhase::Start)
	{
		return !Start();
	}
	if (!IsValid(Marker) || !IsValid(Peer) || !IsValid(Asset))
	{
		Test.AddError(TEXT("The preview fixture lost a marker or query asset."));
		return true;
	}

	// Actor ticks are queued once per engine frame, even when UWorld::Tick is called repeatedly.
	World.Step();
	++PhaseTicks;
	switch (Phase)
	{
	case EPhase::FirstPreview:
		if (!Marker->IsRunningPreview() && !Peer->IsRunningPreview())
		{
			return !CheckFirstPreview();
		}
		break;
	case EPhase::Rerun:
		if (!Marker->IsRunningPreview())
		{
			return !CheckRerun();
		}
		break;
	case EPhase::Firing:
		if (!Marker->IsRunningPreview())
		{
			return !CheckFiringPreview();
		}
		break;
	case EPhase::QueueReplacement:
		if (!Marker->IsRunningPreview() || Marker->GetPreview().IsPending())
		{
			return !ReplaceNavigation();
		}
		break;
	case EPhase::Replacement:
		if (!Marker->IsRunningPreview())
		{
			return CheckReplacement();
		}
		break;
	default:
		return true;
	}
	if (PhaseTicks >= FSteps::TickLimit)
	{
		ReportTimeout();
		return true;
	}
	return false;
}

void FSpatialNativePreviewRun::SetPhase(EPhase Next)
{
	Phase = Next;
	PhaseTicks = 0;
}

void FSpatialNativePreviewRun::ReportTimeout()
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	FSpatialEditorPreviewTileLease Inspector;
	FSpatialTileObservation Observation;
	const ESpatialStatus Acquired = Host.AcquireEditorPreviewTile(Key, Inspector);
	ESpatialStatus Observed = ESpatialStatus::Unavailable;
	if (Acquired == ESpatialStatus::Ready)
	{
		Observed = Host.ObserveTile(Inspector.Tile, Observation);
		const ESpatialStatus Released = Host.ReleaseEditorPreviewTile(Inspector);
		Test.TestTrue(TEXT("Timeout inspection releases its tile lease"), Released == ESpatialStatus::Ready);
	}
	Test.AddError(FString::Printf(
		TEXT("Editor preview phase %u timed out after %d viewport frames. Marker: %s. Peer: %s. Marker tick enabled/registered: %d/%d. Tile acquire/observe/build: %u/%u/%u."),
		static_cast<unsigned>(Phase), PhaseTicks, *Marker->PreviewStatus, *Peer->PreviewStatus,
		Marker->IsActorTickEnabled(), Marker->PrimaryActorTick.IsTickFunctionRegistered(), static_cast<unsigned>(Acquired),
		static_cast<unsigned>(Observed), static_cast<unsigned>(Observation.Status)));
}

bool FSpatialNativePreviewRun::Start()
{
	FIntPoint XY;
	constexpr double LowWallHeight = 90.0;
	if (!Test.TestTrue(TEXT("Build a real Editor world with low-wall navigation and collision"),
		World.Start(LowWallHeight, EWorldType::Editor) && World.FindWallTile(XY)))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	Key = {1, World.GetTileId(XY)};
	FSpatialTileHandle Unchanged;
	Test.TestTrue(TEXT("Editor worlds reject the game tile registration path"),
		Host.RegisterTile(Key, Unchanged) == ESpatialStatus::Unavailable && Unchanged.Generation == 0);

	const FVector MarkerOrigin(-120, 110, 30);
	Marker = World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(MarkerOrigin, FRotator::ZeroRotator);
	Peer = World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(MarkerOrigin, FRotator::ZeroRotator);
	Asset = NewObject<UNexusSpatialQuery>();
	if (!Test.TestTrue(TEXT("Place two editor-only preview markers on one native tile"),
		IsValid(Marker) && IsValid(Peer) && IsValid(Asset)))
	{
		return false;
	}
	Asset->QueryId = 612;
	Asset->Radius = 2.0;
	Asset->ResultLimit = 1;
	if (!Test.TestTrue(TEXT("Publish the saved authoring baseline"), Asset->RecookAuthoring() == ESpatialStatus::Ready))
	{
		return false;
	}
	Baseline = Asset->AcquireRevision();
	Asset->PathWeight = 0.25;
	if (!Test.TestTrue(TEXT("Unsaved definition cooks without mutating the installed revision"),
		Asset->CookAuthoring(Captured) == ESpatialStatus::Ready && Captured && Baseline
			&& Captured->GetRevision() != Baseline->GetRevision()))
	{
		return false;
	}
	Marker->Query = Asset;
	Peer->Query = Asset;
	Marker->RunPreview();
	Peer->RunPreview();
	Asset->PathWeight = 0.75;
	if (!Test.TestTrue(TEXT("Both markers start in the real Editor world"),
		Marker->IsRunningPreview() && Peer->IsRunningPreview()))
	{
		return false;
	}
	SetPhase(EPhase::FirstPreview);
	return true;
}

bool FSpatialNativePreviewRun::CheckFirstPreview()
{
	if (!Test.TestTrue(TEXT("The marker runs to a captured cover result on Editor viewport ticks"),
		Marker->GetPreview().GetResult().Count == 1 && Marker->GetPreview().GetDefinitionRevision() == Captured->GetRevision()))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	First = Marker->GetPreview().GetResult();
	Test.AddInfo(FString::Printf(TEXT("Cover preview completed after %d viewport frames. %s"), PhaseTicks, *Marker->PreviewStatus));
	Test.TestTrue(TEXT("Concurrent markers share one valid tile revision"),
		Peer->GetPreview().GetResult().Count == 1 && Peer->GetPreview().GetResult().Revision == First.Revision
			&& Peer->GetPreview().GetResult().Rows[0].Key == First.Rows[0].Key);
	bool bSelected = false;
	bool bRejected = false;
	bool bObservedRay = false;
	for (const FSpatialPreviewDrawRecord& Record : Marker->GetPreview().GetDrawRecords())
	{
		if (Record.Kind == ESpatialPreviewDrawKind::Candidate)
		{
			bSelected |= Record.Disposition == ESpatialQueryDisposition::Selected && Record.Score == First.Rows[0].Score;
			bRejected |= Record.Disposition != ESpatialQueryDisposition::Selected && Record.Disposition != ESpatialQueryDisposition::Ranked
				&& Record.Disposition != ESpatialQueryDisposition::Pending;
		}
		bObservedRay |= Record.Kind == ESpatialPreviewDrawKind::BlockedRay;
	}
	bool bHasScoreLabel = false;
	bool bHasRejectLabel = false;
	for (const FSpatialPreviewLabel& Label : Marker->GetPreview().GetLabels())
	{
		bHasScoreLabel |= Label.Record.Disposition == ESpatialQueryDisposition::Selected && Label.Text.Contains(TEXT("score"));
		bHasRejectLabel |= Label.Record.Disposition != ESpatialQueryDisposition::Selected && !Label.Text.IsEmpty();
	}
	Test.TestTrue(TEXT("Bounded viewport labels bind selected scores and rejection reasons"), bHasScoreLabel && bHasRejectLabel);
	Test.TestTrue(TEXT("Preview owns selected scores, rejection reasons and actual blocking-ray draw records"),
		bSelected && bRejected && bObservedRay && First.Diagnostics && First.Stats.NavSearches == 1 && First.Stats.RaysSubmitted > 0
			&& First.Diagnostics->GetRays().size() + First.Diagnostics->GetOmittedRays() == First.Stats.RaysSubmitted);
	Test.TestTrue(TEXT("Preview did not install its temporary cooked revision"),
		Asset->AcquireRevision().get() == Baseline.get());

	Peer->RunPreview();
	if (!Test.TestTrue(TEXT("Immediate rerun enters the next preview"), Peer->IsRunningPreview()))
	{
		return false;
	}
	Peer->UnregisterAllComponents();
	Test.TestTrue(TEXT("Removing components aborts the preview without actor destruction"), !Peer->IsRunningPreview());
	Marker->RunPreview();
	if (!Test.TestTrue(TEXT("The other marker can start after component teardown"), Marker->IsRunningPreview()))
	{
		return false;
	}
	SetPhase(EPhase::Rerun);
	return true;
}

bool FSpatialNativePreviewRun::CheckRerun()
{
	if (!Test.TestTrue(TEXT("Rerun finishes through component teardown and tile retirement"),
		Marker->GetPreview().GetResult().Count == 1
			&& Marker->GetPreview().GetDefinitionRevision() != Captured->GetRevision()))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	World.Step();
	FSpatialTileHandle Tile;
	FSpatialRevision Revision;
	if (!Test.TestTrue(TEXT("Register the same editor tile for a runtime query"), FSteps::ReadyTile(World, Key, Tile, Revision)))
	{
		return false;
	}
	const FVector MarkerOrigin = Marker->GetActorLocation();
	const FVector Target = MarkerOrigin + Marker->TargetOffset;
	FSpatialWorldQueryRequest Request;
	Request.Tile = Tile;
	Request.Revision = Revision;
	Request.Definition = Captured->GetDefinition();
	Request.Origin = {MarkerOrigin.X / 100, MarkerOrigin.Y / 100, MarkerOrigin.Z / 100};
	Request.Target = {Target.X / 100, Target.Y / 100, Target.Z / 100};
	Request.Requester = 91;
	Request.Sequence = 1;
	FSpatialWorldQueryTicket Ticket;
	FSpatialQueryResult Runtime;
	Test.TestTrue(TEXT("Runtime and preview use identical ranking and pose on the same scene"),
		Host.SubmitQuery(Request, Ticket) == ESpatialStatus::Pending
			&& FSteps::WaitForRuntime(World, Ticket, Runtime) && Runtime.Count == First.Count
			&& Runtime.Rows[0].Key == First.Rows[0].Key && Runtime.Rows[0].Score == First.Rows[0].Score
			&& Runtime.Rows[0].Eye == First.Rows[0].Eye && !Runtime.Diagnostics);

	FSpatialEditorPreviewSession Abandoned;
	constexpr std::size_t ReuseCount = FSpatialQueryServiceLimits::MaxSlots + 1;
	for (std::size_t Index = 0; Index < ReuseCount; ++Index)
	{
		++Request.Sequence;
		if (!Test.TestTrue(TEXT("Abandoned previews release their terminal ticket slots"),
			Abandoned.Begin(Host, Captured, Request) == ESpatialStatus::Pending))
		{
			return false;
		}
		Abandoned.Abandon();
		World.Step();
	}
	Test.TestTrue(TEXT("Retire the direct-query tile before previewing firing positions"),
		Host.RetireTile(Tile) == ESpatialStatus::Ready);
	Asset->Kind = ENexusSpatialQueryKind::FindFiringPosition;
	Marker->RunPreview();
	if (!Test.TestTrue(TEXT("Authoring can start firing-position preview using the same marker"), Marker->IsRunningPreview()))
	{
		return false;
	}
	SetPhase(EPhase::Firing);
	return true;
}

bool FSpatialNativePreviewRun::CheckFiringPreview()
{
	if (!Test.TestTrue(TEXT("Authoring can finish firing-position preview using the same marker"),
		Marker->GetPreview().GetResult().Count == 1
			&& Marker->GetPreview().GetResult().Rows[0].Pose != ESpatialQueryPose::Crouch
			&& Marker->GetPreview().GetDefinitionRevision() != Captured->GetRevision()))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	Test.AddInfo(Marker->PreviewStatus);
	LastGood = Marker->GetPreview().GetDefinitionRevision();
	Marker->RunPreview();
	SetPhase(EPhase::QueueReplacement);
	return true;
}

bool FSpatialNativePreviewRun::ReplaceNavigation()
{
	if (!Test.TestTrue(TEXT("Queue a preview query on the old native navigation before replacement"),
		Marker->GetPreview().IsPending()))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	World.Step();
	if (!Test.TestTrue(TEXT("Replace and rebuild the real native navigation instance"), World.ReplaceNavigation()))
	{
		return false;
	}
	SetPhase(EPhase::Replacement);
	return true;
}

bool FSpatialNativePreviewRun::CheckReplacement()
{
	Test.TestTrue(TEXT("Native nav replacement fences publication and retains the last valid preview"),
		Marker->GetPreview().GetDefinitionRevision() == LastGood && Marker->PreviewStatus.Contains(TEXT("revision changed")));
	World.Stop();
	return true;
}
}
#endif
