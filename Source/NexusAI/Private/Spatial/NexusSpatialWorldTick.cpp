#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialWorldState.h"
#include "Templates/UnrealTemplate.h"

using namespace Nexus::Spatial;

void UNexusSpatialWorldSubsystem::Tick(float DeltaTime)
{
	if (!IsInGameThread() || !IsInitialized() || bIsCallingProviders || !State)
	{
		return;
	}
#if WITH_EDITOR
	if (CanContinueProviderCalls())
	{
		RetireDiscardedEditorTiles();
	}
#endif
	if (State && CanContinueProviderCalls())
	{
		const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
		Super::Tick(DeltaTime);
		State->Physics->Pump();
		if (CanContinueProviderCalls())
		{
			AdvanceJobs();
		}
		if (CanContinueProviderCalls())
		{
			TickQueries();
		}
		if (CanContinueProviderCalls())
		{
			AdmitJobs();
		}
	}
	FinishProviderCalls();
}

void UNexusSpatialWorldSubsystem::AdvanceJobs()
{
	for (FSpatialWorldTile& Tile : State->Tiles)
	{
		if (!Tile.Job.IsBusy())
		{
			continue;
		}
		const FSpatialRevision Current = Tile.bIsRetired ? FSpatialRevision{} : Tile.Observation.Requested;
		FSpatialCoverLease Completed;
		const ESpatialStatus Status = Tile.Job.Advance(Current, Completed);
		if (!CanContinueProviderCalls())
		{
			return;
		}
		if (Completed)
		{
			Tile.Observation.Active = MoveTemp(Completed);
		}
		if (Tile.bIsRetired && Status != ESpatialStatus::Pending)
		{
			Tile.Release();
		}
		else if (!Tile.bIsQueued)
		{
			Tile.Observation.Status = Status;
		}
	}
}

void UNexusSpatialWorldSubsystem::AdmitJobs()
{
	const std::size_t First = State->AdmissionCursor;
	std::size_t Admitted = 0;
	for (std::size_t Offset = 0; Offset < State->Tiles.size() && Admitted < FSpatialWorldState::AdmissionsPerTick; ++Offset)
	{
		const std::size_t Index = (First + Offset) % State->Tiles.size();
		FSpatialWorldTile& Tile = State->Tiles[Index];
		if (!Tile.bIsQueued || Tile.Job.IsBusy())
		{
			continue;
		}
		Tile.bIsQueued = false;
		++Admitted;
		State->AdmissionCursor = (Index + 1) % State->Tiles.size();
		const ESpatialStatus Prepared = Tile.Job.Prepare({});
		Tile.Observation.Status = Prepared == ESpatialStatus::Ready
			? Tile.Job.Begin(*State, *State, Tile.Observation.Requested) : Prepared;
		if (!CanContinueProviderCalls())
		{
			return;
		}
	}
}
