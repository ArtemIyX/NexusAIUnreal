#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialPreviewScene.h"
#include "Engine/World.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"

using namespace Nexus::Spatial;

ANexusSpatialQueryPreview::ANexusSpatialQueryPreview()
{
	SetRootComponent(CreateDefaultSubobject<UNexusSpatialPreviewScene>(TEXT("Preview")));
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bAllowTickBeforeBeginPlay = true;
	ObservationSamples.AddDefaulted();
}
bool ANexusSpatialQueryPreview::IsEditorOnly() const { return true; }
bool ANexusSpatialQueryPreview::ShouldTickIfViewportsOnly() const { return true; }
void ANexusSpatialQueryPreview::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvancePreview();
}
void ANexusSpatialQueryPreview::RunPreview()
{
	if (!IsInGameThread() || bIsAdvancing || IsRunningPreview())
	{
		UE_LOG(LogTemp, Warning, TEXT("Spatial preview rejected an overlapping or off-thread request."));
		return;
	}
	const TStrongObjectPtr<ANexusSpatialQueryPreview> KeepAlive(this);
	const TGuardValue<bool> Advancing(bIsAdvancing, true);
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType != EWorldType::Editor || World->bIsTearingDown)
	{
		FinishPreview(ESpatialStatus::Unavailable);
		return;
	}
	const uint64 Epoch = ++PreviewEpoch;
	const ESpatialStatus Prepared = PrepareContext(GetActorTransform());
	if (Prepared != ESpatialStatus::Ready)
	{
		FinishPreview(Prepared);
		return;
	}
	const ESpatialStatus Started = Context.Overwatch
		? Controller.BeginOverwatch(*World, Context) : Controller.Begin(*World, WaitingDefinition, Context);
	WaitingDefinition.reset();
	Context = {};
	if (Epoch != PreviewEpoch || !IsValid(this)) { return; }
	if (Started == ESpatialStatus::Pending)
	{
		PreviewStatus = TEXT("Running isolated preview");
		SetActorTickEnabled(true);
	}
	else { FinishPreview(Started); }
}
void ANexusSpatialQueryPreview::CancelPreview()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogTemp, Warning, TEXT("Spatial preview cancellation requires the game thread."));
		return;
	}
	if (Controller.IsPending())
	{
		const auto Cancelled = Controller.Cancel();
		FinishPreview(Cancelled == ESpatialStatus::Ready ? ESpatialStatus::Cancelled : Cancelled);
	}
}
Nexus::AIRuntime::FSpatialClientResult ANexusSpatialQueryPreview::TryQueueTerrain(FSpatialTerrainGrid Grid,
	std::span<const FSpatialTerrainSample> Samples)
{
	return Controller.TryQueueTerrain(Grid, Samples);
}
void ANexusSpatialQueryPreview::AdvancePreview()
{
	if (!IsInGameThread() || bIsAdvancing || !IsValid(this)) { return; }
	const auto Status = Controller.GetStatus();
	if (IsActorTickEnabled() && Status != ESpatialStatus::Pending)
	{
		const TStrongObjectPtr<ANexusSpatialQueryPreview> KeepAlive(this);
		const TGuardValue<bool> Advancing(bIsAdvancing, true);
		FinishPreview(Status, Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty);
	}
}
void ANexusSpatialQueryPreview::Destroyed()
{
	ReleasePreview();
	Super::Destroyed();
}
void ANexusSpatialQueryPreview::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleasePreview();
	Super::EndPlay(EndPlayReason);
}
void ANexusSpatialQueryPreview::PostUnregisterAllComponents()
{
	ReleasePreview();
	Super::PostUnregisterAllComponents();
}
void ANexusSpatialQueryPreview::ReleasePreview()
{
	++PreviewEpoch;
	Controller.Close();
	WaitingDefinition.reset();
	Context = {};
	SetActorTickEnabled(false);
}
void ANexusSpatialQueryPreview::FinishPreview(ESpatialStatus Status, bool bPublished)
{
	ReleasePreview();
	const auto& Preview = Controller.GetPreview();
	const auto Artifact = Preview.GetResult();
	Nexus::AIRuntime::FSpatialQueryArtifactView Result;
	if (bPublished && Artifact && Artifact->GetQueryView(Result))
	{
		if (Preview.IsPublishedOverwatch())
		{
			const FString Terrain = Result.TerrainRevision.IsValid()
				? FString::Printf(TEXT("%llu/%llu/%llu"), static_cast<uint64>(Result.TerrainRevision.Tile),
					static_cast<uint64>(Result.TerrainRevision.Navigation), static_cast<uint64>(Result.TerrainRevision.Collision))
				: TEXT("none");
			PreviewStatus = FString::Printf(TEXT("Overwatch | Nav %llu | Terrain %s | Exposure %s | %llu candidates, %llu rays, %llu selected"),
				static_cast<uint64>(Result.Revision.Navigation), *Terrain, Result.Exposure.PublicationId != 0 ? TEXT("published") : TEXT("static"),
				static_cast<uint64>(Result.Stats.Generated), static_cast<uint64>(Result.Stats.RaysSubmitted),
				static_cast<uint64>(Result.Rows.size()));
		}
		else
		{
			PreviewStatus = FString::Printf(TEXT("Revision %llu | Tile %llu/%llu/%llu | %llu candidates, %llu nav, %llu rays, %llu selected"),
				static_cast<uint64>(Result.DefinitionRevision), static_cast<uint64>(Result.Revision.Tile),
				static_cast<uint64>(Result.Revision.Navigation), static_cast<uint64>(Result.Revision.Collision),
				static_cast<uint64>(Result.Stats.Generated), static_cast<uint64>(Result.Stats.NavQualified),
				static_cast<uint64>(Result.Stats.RaysSubmitted), static_cast<uint64>(Result.Rows.size()));
		}
		return;
	}
	switch (Status)
	{
	case ESpatialStatus::Unavailable: PreviewStatus = TEXT("Preview needs loaded navigation and available spatial providers"); break;
	case ESpatialStatus::InvalidInput: PreviewStatus = TEXT("Preview inputs or query settings are invalid"); break;
	case ESpatialStatus::Cancelled: PreviewStatus = TEXT("Preview cancelled"); break;
	case ESpatialStatus::StaleRevision: PreviewStatus = TEXT("Preview tile or provider revision changed"); break;
	case ESpatialStatus::Capacity: PreviewStatus = TEXT("Preview tile, query or retained result slots are full"); break;
	case ESpatialStatus::RayBudgetExhausted: PreviewStatus = TEXT("Preview visibility ray budget was exhausted"); break;
	case ESpatialStatus::Expired: PreviewStatus = TEXT("Preview expired while awaiting external provider I/O"); break;
	default: PreviewStatus = FString::Printf(TEXT("Preview ended with status %u"), static_cast<unsigned>(Status)); break;
	}
}
