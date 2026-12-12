#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialPreviewScene.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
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

bool ANexusSpatialQueryPreview::IsEditorOnly() const
{
	return true;
}

bool ANexusSpatialQueryPreview::ShouldTickIfViewportsOnly() const
{
	return true;
}

void ANexusSpatialQueryPreview::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvancePreview();
}

void ANexusSpatialQueryPreview::RunPreview()
{
	if (!IsInGameThread() || bIsAdvancing || IsRunningPreview())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType != EWorldType::Editor || World->bIsTearingDown)
	{
		FinishPreview(ESpatialStatus::Unavailable);
		return;
	}
	const FTransform Transform = GetActorTransform();
	const ESpatialStatus Prepared = PrepareContext(Transform);
	if (Prepared != ESpatialStatus::Ready)
	{
		FinishPreview(Prepared);
		return;
	}
	UNexusSpatialWorldSubsystem* Host = World->GetSubsystem<UNexusSpatialWorldSubsystem>();
	const ESpatialStatus Located = FindPreviewTile(Transform.GetLocation(), TileAddress);
	if (!Host || Located != ESpatialStatus::Ready)
	{
		FinishPreview(Host ? Located : ESpatialStatus::Unavailable);
		return;
	}
	PreviewHost = Host;
	bIsWaitingForTile = true;
	WaitingForTileTicks = 0;
	PreviewStatus = TEXT("Waiting for preview tile");
	SetActorTickEnabled(true);
	AdvancePreview();
}

void ANexusSpatialQueryPreview::CancelPreview()
{
	if (!IsInGameThread())
	{
		return;
	}
	if (bIsWaitingForTile)
	{
		FinishPreview(ESpatialStatus::Cancelled);
	}
	else if (Preview.IsPending())
	{
		const ESpatialStatus Status = Preview.Cancel();
		if (Status != ESpatialStatus::Ready)
		{
			FinishPreview(Status);
		}
	}
}

ESpatialStatus ANexusSpatialQueryPreview::AcquireTile(UNexusSpatialWorldSubsystem& Host)
{
	const uint64 Epoch = PreviewEpoch;
	const FSpatialTileKey Key = TileAddress.Key;
	const TWeakObjectPtr<UNexusSpatialWorldSubsystem> CandidateHost(&Host);
	FSpatialEditorPreviewTileLease Candidate;
	const ESpatialStatus Acquired = Host.AcquireEditorPreviewTile(Key, Candidate);
	if (Acquired != ESpatialStatus::Ready)
	{
		return Acquired;
	}
	UNexusSpatialWorldSubsystem* CurrentHost = CandidateHost.Get();
	if (!CurrentHost)
	{
		return ESpatialStatus::StaleRevision;
	}
	ESpatialStatus Status = ESpatialStatus::Cancelled;
	FSpatialTileObservation Observation;
	if (Epoch == PreviewEpoch && IsValid(this))
	{
		Status = CurrentHost->ObserveTile(Candidate.Tile, Observation);
		if (Status == ESpatialStatus::Ready && !Observation.Requested.IsValid())
		{
			Observation.Requested = {Key, Candidate.Tile.Generation, 1, 1};
			Status = CurrentHost->RequestTile(Candidate.Tile, Observation.Requested);
			if (Status == ESpatialStatus::Pending)
			{
				Status = ESpatialStatus::Ready;
			}
		}
	}
	CurrentHost = CandidateHost.Get();
	if (!CurrentHost)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Status != ESpatialStatus::Ready || Epoch != PreviewEpoch || !IsValid(this))
	{
		const ESpatialStatus Released = CurrentHost->ReleaseEditorPreviewTile(Candidate);
		if (Released == ESpatialStatus::InvalidInput)
		{
			UE_LOG(LogTemp, Warning, TEXT("Spatial preview could not release its candidate tile lease."));
		}
		return Status == ESpatialStatus::Ready ? ESpatialStatus::Cancelled : Status;
	}
	TileLease = Candidate;
	Context.Tile = Candidate.Tile;
	Context.Requester = Candidate.Generation;
	Context.Sequence = 1;
	Context.Revision = Observation.Requested;
	PreviewStatus = TEXT("Building cover");
	return ESpatialStatus::Ready;
}

void ANexusSpatialQueryPreview::AdvancePreview()
{
	if (!IsInGameThread() || bIsAdvancing || !IsValid(this) || !IsRunningPreview())
	{
		return;
	}
	const TStrongObjectPtr<ANexusSpatialQueryPreview> KeepAlive(this);
	const TGuardValue<bool> Advancing(bIsAdvancing, true);
	AdvancePreviewInternal();
}

void ANexusSpatialQueryPreview::AdvancePreviewInternal()
{
	const uint64 Epoch = PreviewEpoch;
	if (!IsPreviewTileCurrent())
	{
		FinishPreview(ESpatialStatus::StaleRevision);
		return;
	}
	if (Preview.IsPending())
	{
		const ESpatialStatus Status = Preview.Advance();
		if (Status != ESpatialStatus::Pending)
		{
			FinishPreview(Status, Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty);
		}
		return;
	}
	UNexusSpatialWorldSubsystem* Host = PreviewHost.Get();
	if (!Host)
	{
		FinishPreview(ESpatialStatus::StaleRevision);
		return;
	}
	if (TileLease.Generation == 0)
	{
		constexpr int32 MaxWaitTicks = 120;
		const ESpatialStatus Acquired = AcquireTile(*Host);
		if (Epoch != PreviewEpoch || !IsValid(this))
		{
			return;
		}
		if (Acquired == ESpatialStatus::Capacity && ++WaitingForTileTicks <= MaxWaitTicks && TileLease.Generation == 0)
		{
			return;
		}
		if (Acquired != ESpatialStatus::Ready)
		{
			FinishPreview(Acquired);
			return;
		}
	}
	FSpatialTileObservation Observation;
	const ESpatialStatus Observed = Host->ObserveTile(TileLease.Tile, Observation);
	if (Observed != ESpatialStatus::Ready || Observation.Requested != Context.Revision)
	{
		FinishPreview(Observed == ESpatialStatus::Ready ? ESpatialStatus::StaleRevision : Observed);
		return;
	}
	if (Observation.Status == ESpatialStatus::Pending)
	{
		return;
	}
	const bool bAllowsCoverFailure = Context.Overwatch || WaitingDefinition->GetDefinition().bAllowsNavFallback;
	if (Observation.Status != ESpatialStatus::Ready && Observation.Status != ESpatialStatus::Empty && !bAllowsCoverFailure)
	{
		FinishPreview(Observation.Status);
		return;
	}
	const ESpatialStatus Status = Context.Overwatch
		? Preview.BeginOverwatch(*Host, Context) : Preview.Begin(*Host, WaitingDefinition, Context);
	if (Epoch != PreviewEpoch || !IsValid(this))
	{
		return;
	}
	bIsWaitingForTile = false;
	WaitingDefinition.reset();
	if (Status == ESpatialStatus::Pending)
	{
		PreviewStatus = TEXT("Running query");
	}
	else
	{
		FinishPreview(Status);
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
	Preview.Abandon();
	bIsWaitingForTile = false;
	WaitingDefinition.reset();
	Context = {};
	if (UNexusSpatialWorldSubsystem* Host = PreviewHost.Get(); Host && TileLease.Generation != 0)
	{
		const ESpatialStatus Status = Host->ReleaseEditorPreviewTile(TileLease);
		if (Status == ESpatialStatus::InvalidInput)
		{
			UE_LOG(LogTemp, Warning, TEXT("Spatial preview tile retirement requires the game thread."));
		}
	}
	TileLease = {};
	PreviewHost.Reset();
	SetActorTickEnabled(false);
}

void ANexusSpatialQueryPreview::FinishPreview(ESpatialStatus Status, bool bPublished)
{
	const bool bIsOverwatch = Context.Overwatch.has_value() || Mode == ESpatialPreviewMode::Overwatch;
	ReleasePreview();
	const FSpatialQueryResult& Result = Preview.GetResult();
	if (bPublished && Preview.IsPublishedOverwatch())
	{
		const FString Terrain = Result.TerrainRevision.IsValid()
			? FString::Printf(TEXT("%llu/%llu/%llu"), static_cast<uint64>(Result.TerrainRevision.Tile),
				static_cast<uint64>(Result.TerrainRevision.Navigation), static_cast<uint64>(Result.TerrainRevision.Collision))
			: TEXT("none");
		const FString Exposure = Result.ExposureRevision.IsValid()
			? FString::Printf(TEXT("%llu/%llu/%llu"), static_cast<uint64>(Result.ExposureRevision.Tile),
				static_cast<uint64>(Result.ExposureRevision.Navigation), static_cast<uint64>(Result.ExposureRevision.Collision))
			: TEXT("static");
		PreviewStatus = FString::Printf(TEXT("Overwatch | Nav %llu | Terrain %s | Exposure %s | %llu candidates, %llu rays, %llu selected"),
			static_cast<uint64>(Result.Revision.Navigation), *Terrain, *Exposure, static_cast<uint64>(Result.Stats.Generated),
			static_cast<uint64>(Result.Stats.RaysSubmitted), static_cast<uint64>(Result.Count));
	}
	else if (bPublished)
	{
		PreviewStatus = FString::Printf(TEXT("Revision %llu | Tile %llu/%llu/%llu | %llu candidates, %llu nav, %llu rays, %llu selected"),
			static_cast<uint64>(Preview.GetDefinitionRevision()), static_cast<uint64>(Result.Revision.Tile),
			static_cast<uint64>(Result.Revision.Navigation), static_cast<uint64>(Result.Revision.Collision),
			static_cast<uint64>(Result.Stats.Generated), static_cast<uint64>(Result.Stats.NavQualified),
			static_cast<uint64>(Result.Stats.RaysSubmitted), static_cast<uint64>(Result.Count));
	}
	else if (Status == ESpatialStatus::Unavailable)
	{
		PreviewStatus = bIsOverwatch
			? TEXT("Overwatch needs current terrain or cover, loaded navigation and both spatial providers")
			: TEXT("Preview needs a query asset, loaded navigation and both spatial providers");
	}
	else if (Status == ESpatialStatus::InvalidInput)
	{
		PreviewStatus = TEXT("Preview inputs or query settings are invalid");
	}
	else if (Status == ESpatialStatus::Cancelled)
	{
		PreviewStatus = TEXT("Preview cancelled");
	}
	else if (Status == ESpatialStatus::StaleRevision)
	{
		PreviewStatus = TEXT("Preview tile or provider revision changed");
	}
	else if (Status == ESpatialStatus::Capacity)
	{
		PreviewStatus = TEXT("Preview tile or query slots are full");
	}
	else if (Status == ESpatialStatus::RayBudgetExhausted)
	{
		PreviewStatus = TEXT("Preview visibility ray budget was exhausted");
	}
	else if (Status == ESpatialStatus::Empty)
	{
		PreviewStatus = TEXT("No walkable preview origin");
	}
	else
	{
		PreviewStatus = FString::Printf(TEXT("Preview ended with status %u"), static_cast<unsigned>(Status));
	}
}
