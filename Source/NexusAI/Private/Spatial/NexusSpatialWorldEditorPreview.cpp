#include "Spatial/NexusSpatialWorldSubsystem.h"

#if WITH_EDITOR
#include "SpatialWorldState.h"
#include "Engine/World.h"
#include <limits>

using namespace Nexus::Spatial;

ESpatialStatus UNexusSpatialWorldSubsystem::AcquireEditorPreviewTile(const FSpatialTileKey& Key,
	FSpatialEditorPreviewTileLease& Out)
{
	if (!IsInGameThread() || bIsCallingProviders || !Key.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->WorldType != EWorldType::Editor || !CanContinueProviderCalls())
	{
		return ESpatialStatus::Unavailable;
	}
	if (NextPreviewHolder == std::numeric_limits<std::uint64_t>::max())
	{
		return ESpatialStatus::Capacity;
	}
	std::size_t Free = 0;
	FSpatialTileHandle Handle;
	if (State)
	{
		while (Free < State->PreviewHolders.size() && State->PreviewHolders[Free].Generation != 0)
		{
			++Free;
		}
		if (Free == State->PreviewHolders.size())
		{
			return ESpatialStatus::Capacity;
		}
		for (std::uint32_t Index = 0; Index < State->Tiles.size(); ++Index)
		{
			const FSpatialWorldTile& Existing = State->Tiles[Index];
			if (Existing.Key == Key)
			{
				if (!Existing.bIsManagedPreview || Existing.bIsRetired)
				{
					return ESpatialStatus::Capacity;
				}
				Handle = {Index, Existing.Generation, Key, FObjectKey(this)};
				break;
			}
		}
	}
	if (Handle.Generation == 0)
	{
		const ESpatialStatus Registered = RegisterEditorPreviewTile(Key, Handle);
		if (Registered != ESpatialStatus::Ready)
		{
			return Registered;
		}
		State->Tiles[Handle.Slot].bIsManagedPreview = true;
	}
	++State->Tiles[Handle.Slot].PreviewHolders;
	State->DiscardedPreviewTiles[Handle.Slot] = {};
	FSpatialEditorPreviewTileLease& Holder = State->PreviewHolders[Free];
	Holder = {Handle, static_cast<std::uint32_t>(Free), NextPreviewHolder++};
	Out = Holder;
	return ESpatialStatus::Ready;
}

ESpatialStatus UNexusSpatialWorldSubsystem::ReleaseEditorPreviewTile(const FSpatialEditorPreviewTileLease& Lease)
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || Lease.Tile.Issuer != FObjectKey(this) || Lease.Generation == 0
		|| Lease.Holder >= State->PreviewHolders.size() || Lease.Tile.Slot >= State->Tiles.size())
	{
		return ESpatialStatus::StaleRevision;
	}
	FSpatialEditorPreviewTileLease& Holder = State->PreviewHolders[Lease.Holder];
	FSpatialWorldTile& Tile = State->Tiles[Lease.Tile.Slot];
	if (Holder.Generation != Lease.Generation || Holder.Tile != Lease.Tile || Tile.Generation != Lease.Tile.Generation
		|| Tile.PreviewHolders == 0)
	{
		return ESpatialStatus::StaleRevision;
	}
	Holder = {};
	if (--Tile.PreviewHolders == 0)
	{
		State->DiscardedPreviewTiles[Lease.Tile.Slot] = Lease.Tile;
	}
	return ESpatialStatus::Ready;
}

void UNexusSpatialWorldSubsystem::RetireDiscardedEditorTiles()
{
	for (std::size_t Index = 0; State && Index < State->DiscardedPreviewTiles.size(); ++Index)
	{
		const FSpatialTileHandle Handle = State->DiscardedPreviewTiles[Index];
		if (Handle.Generation == 0)
		{
			continue;
		}
		State->DiscardedPreviewTiles[Index] = {};
		const ESpatialStatus Retired = RetireTile(Handle);
		if (State && Retired != ESpatialStatus::Ready && Retired != ESpatialStatus::Pending && Retired != ESpatialStatus::StaleRevision)
		{
			State->DiscardedPreviewTiles[Index] = Handle;
		}
	}
}
#endif
