#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialHostTrace.h"
#include "SpatialWorldState.h"
#include "Engine/World.h"
#include "Templates/UnrealTemplate.h"
#include <limits>

using namespace Nexus::Spatial;

ESpatialStatus UNexusSpatialWorldSubsystem::SetPhysicsRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current)
{
	if (State->QueryGeneration != 0)
	{
		const ESpatialStatus Valid = State->Queries->CanSetTileRevision(Key, Current);
		if (Valid != ESpatialStatus::Ready)
		{
			return Valid;
		}
	}
	ESpatialStatus Status;
	{
		const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
		Status = State->Physics->SetTileRevision(Key, Current);
	}
	FinishProviderCalls();
	if (!State)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Status == ESpatialStatus::Ready && State->QueryGeneration != 0
		&& State->Queries->SetTileRevision(Key, Current) != ESpatialStatus::Ready)
	{
		State->Queries->BeginShutdown();
		State->QueryGeneration = 0;
	}
	return Status;
}

ESpatialStatus UNexusSpatialWorldSubsystem::RegisterTile(const FSpatialTileKey& Key, FSpatialTileHandle& Out)
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType == EWorldType::Editor)
	{
		return ESpatialStatus::Unavailable;
	}
	return RegisterTileInternal(Key, Out);
}

#if WITH_EDITOR
ESpatialStatus UNexusSpatialWorldSubsystem::RegisterEditorPreviewTile(const FSpatialTileKey& Key, FSpatialTileHandle& Out)
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType != EWorldType::Editor)
	{
		return ESpatialStatus::Unavailable;
	}
	return RegisterTileInternal(Key, Out);
}
#endif

ESpatialStatus UNexusSpatialWorldSubsystem::RegisterTileInternal(const FSpatialTileKey& Key, FSpatialTileHandle& Out)
{
	if (!IsInGameThread() || !IsInitialized() || bIsCallingProviders || bIsStopping || !Key.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const ESpatialStatus Status = ResolveProviders();
	FinishProviderCalls();
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	FSpatialWorldTile* Free = nullptr;
	std::uint32_t FreeIndex = 0;
	for (std::uint32_t Index = 0; Index < State->Tiles.size(); ++Index)
	{
		FSpatialWorldTile& Tile = State->Tiles[Index];
		if (Tile.Key == Key)
		{
			return Tile.bIsRetired ? ESpatialStatus::Capacity : ESpatialStatus::InvalidInput;
		}
		if (!Free && Tile.Generation == 0)
		{
			Free = &Tile;
			FreeIndex = Index;
		}
	}
	if (!Free || NextGeneration == std::numeric_limits<std::uint64_t>::max())
	{
		return ESpatialStatus::Capacity;
	}
	Free->Key = Key;
	Free->Generation = NextGeneration++;
	Out = {FreeIndex, Free->Generation, Key, FObjectKey(this)};
	return ESpatialStatus::Ready;
}

ESpatialStatus UNexusSpatialWorldSubsystem::RequestTile(FSpatialTileHandle Handle, const FSpatialRevision& Revision)
{
	NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_AnnounceTile);
	if (!IsInGameThread() || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialWorldTile* Tile = FindTile(Handle);
	if (!Tile || Revision.Key != Tile->Key || !Revision.CanFollow(Tile->Observation.Requested))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Revision == Tile->Observation.Requested)
	{
		const ESpatialStatus Status = Tile->Observation.Status;
		if (Status == ESpatialStatus::Pending || Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty)
		{
			return Status;
		}
	}
	const ESpatialStatus PhysicsStatus = SetPhysicsRevision(Revision.Key, &Revision);
	if (PhysicsStatus != ESpatialStatus::Ready)
	{
		return PhysicsStatus;
	}
	if (Revision != Tile->Observation.Requested)
	{
		Tile->QueryNavigation.reset();
	}
	Tile->Observation.Requested = Revision;
	Tile->Observation.Status = ESpatialStatus::Pending;
	Tile->bIsQueued = true;
	return ESpatialStatus::Pending;
}

ESpatialStatus UNexusSpatialWorldSubsystem::RetireTile(FSpatialTileHandle Handle)
{
	NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_RetireTile);
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialWorldTile* Tile = FindTile(Handle);
	if (!Tile)
	{
		return ESpatialStatus::StaleRevision;
	}
#if WITH_EDITOR
	if (Tile->PreviewHolders != 0)
	{
		return ESpatialStatus::Capacity;
	}
#endif
	if (Tile->Observation.Requested.IsValid())
	{
		const ESpatialStatus PhysicsStatus = SetPhysicsRevision(Handle.Key, nullptr);
		if (PhysicsStatus != ESpatialStatus::Ready)
		{
			return PhysicsStatus;
		}
	}
	if (!Tile->Job.IsBusy())
	{
		Tile->Release();
		return ESpatialStatus::Ready;
	}
	Tile->bIsRetired = true;
	Tile->bIsQueued = false;
	Tile->Observation.Active.reset();
	Tile->QueryNavigation.reset();
	Tile->Terrain.reset();
	return ESpatialStatus::Pending;
}

ESpatialStatus UNexusSpatialWorldSubsystem::ObserveTile(FSpatialTileHandle Handle, FSpatialTileObservation& Out) const
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	const FSpatialWorldTile* Tile = FindTile(Handle);
	if (!Tile)
	{
		return ESpatialStatus::StaleRevision;
	}
	Out = Tile->Observation;
	return ESpatialStatus::Ready;
}

FSpatialWorldTile* UNexusSpatialWorldSubsystem::FindTile(FSpatialTileHandle Handle) const
{
	if (!State || bIsCallingProviders || !CanContinueProviderCalls() || Handle.Generation == 0 || Handle.Issuer != FObjectKey(this)
		|| Handle.Slot >= State->Tiles.size())
	{
		return nullptr;
	}
	FSpatialWorldTile& Tile = State->Tiles[Handle.Slot];
	return Tile.Generation == Handle.Generation && Tile.Key == Handle.Key && !Tile.bIsRetired ? &Tile : nullptr;
}
