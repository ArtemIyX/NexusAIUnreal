#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialHostTrace.h"
#include "SpatialWorldState.h"
#include <algorithm>

using namespace Nexus::Spatial;

ESpatialStatus UNexusSpatialWorldSubsystem::PublishTerrain(FSpatialTileHandle Handle, const FSpatialTerrainLease& Terrain)
{
	NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_TerrainPublish);
	if (!IsInGameThread() || !Terrain)
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialWorldTile* Tile = FindTile(Handle);
	if (!Tile || Terrain->GetSource() != Tile->Observation.Requested)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Tile->Terrain && Tile->Terrain->GetSource() == Terrain->GetSource())
	{
		return Tile->Terrain.get() == Terrain.get()
			|| (Tile->Terrain->GetContentId() == Terrain->GetContentId()
				&& std::ranges::equal(Tile->Terrain->GetBytes(), Terrain->GetBytes()))
			? ESpatialStatus::Ready : ESpatialStatus::InvalidInput;
	}
	Tile->Terrain = Terrain;
	return ESpatialStatus::Ready;
}

ESpatialStatus UNexusSpatialWorldSubsystem::AcquireTerrain(FSpatialTileHandle Handle, const FSpatialRevision& Source,
	FSpatialTerrainLease& Out) const
{
	if (!IsInGameThread() || !Source.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const FSpatialWorldTile* Tile = FindTile(Handle);
	if (!Tile || Source != Tile->Observation.Requested)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (!Tile->Terrain || Tile->Terrain->GetSource() != Source)
	{
		return ESpatialStatus::Unavailable;
	}
	Out = Tile->Terrain;
	return ESpatialStatus::Ready;
}
