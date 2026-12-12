#include "Spatial/NexusSpatialQueryPreview.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"

#if WITH_RECAST
#include "Detour/DetourNavMesh.h"
#endif

using namespace Nexus::Spatial;
using namespace Nexus::Spatial::Editor;

#if WITH_RECAST
class FSpatialPreviewRecast
{
public:
	[[nodiscard]] static const ARecastNavMesh* GetDefault(UWorld* World)
	{
		UNavigationSystemV1* Navigation = World ? UNavigationSystemV1::GetCurrent(World) : nullptr;
		return Navigation ? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
	}

	[[nodiscard]] static ESpatialStatus FindLayer(const ARecastNavMesh& Mesh, const dtNavMesh& Native,
		const FVector& Origin, std::uint64_t& Out);
};

ESpatialStatus FSpatialPreviewRecast::FindLayer(const ARecastNavMesh& Mesh, const dtNavMesh& Native,
	const FVector& Origin, std::uint64_t& Out)
{
	int32 X = 0;
	int32 Y = 0;
	bool bInRange = false;
	if (!Mesh.CheckTileIndicesInValidRange(Origin, bInRange) || !bInRange || !Mesh.GetNavMeshTileXY(Origin, X, Y))
	{
		return ESpatialStatus::Unavailable;
	}
	constexpr int32 MaxTileLayers = 64;
	const int32 Count = Native.getTileCountAt(X, Y);
	if (Count <= 0 || Count > MaxTileLayers)
	{
		return Count > MaxTileLayers ? ESpatialStatus::Capacity : ESpatialStatus::Unavailable;
	}
	std::array<const dtMeshTile*, MaxTileLayers> TileLayers;
	if (Native.getTilesAt(X, Y, TileLayers.data(), Count) != Count)
	{
		return ESpatialStatus::Unavailable;
	}
	std::uint64_t Best = 0;
	double BestDistance = 0.0;
	for (const dtMeshTile* Layer : std::span{TileLayers}.first(Count))
	{
		const std::uint64_t Id = Native.getTileRef(Layer);
		const FBox Bounds = Mesh.GetNavMeshTileBounds(FNavTileRef(Id));
		if (Id != 0 && Bounds.IsValid)
		{
			const double Distance = FMath::Abs(Bounds.GetCenter().Z - Origin.Z);
			if (Best == 0 || Distance < BestDistance || (Distance == BestDistance && Id < Best))
			{
				Best = Id;
				BestDistance = Distance;
			}
		}
	}
	Out = Best;
	return Best == 0 ? ESpatialStatus::Unavailable : ESpatialStatus::Ready;
}
#endif

ESpatialStatus ANexusSpatialQueryPreview::FindPreviewTile(const FVector& Origin, FSpatialPreviewTileAddress& Out) const
{
#if WITH_RECAST
	const ARecastNavMesh* Mesh = FSpatialPreviewRecast::GetDefault(GetWorld());
	if (IsValid(Mesh))
	{
		Mesh->BeginBatchQuery();
		const dtNavMesh* Native = Mesh->GetRecastMesh();
		std::uint64_t Id = 0;
		const ESpatialStatus Found = Native ? FSpatialPreviewRecast::FindLayer(*Mesh, *Native, Origin, Id) : ESpatialStatus::Unavailable;
		Mesh->FinishBatchQuery();
		if (Found == ESpatialStatus::Ready)
		{
			constexpr std::uint64_t PreviewWorld = 1;
			Out = {{PreviewWorld, Id}, FObjectKey(Mesh), Native};
		}
		return Found;
	}
#endif
	return ESpatialStatus::Unavailable;
}

bool ANexusSpatialQueryPreview::IsPreviewTileCurrent() const
{
#if WITH_RECAST
	const ARecastNavMesh* Mesh = FSpatialPreviewRecast::GetDefault(GetWorld());
	if (!IsValid(Mesh) || FObjectKey(Mesh) != TileAddress.Mesh)
	{
		return false;
	}
	int32 X = 0;
	int32 Y = 0;
	int32 Layer = 0;
	Mesh->BeginBatchQuery();
	const bool bIsCurrent = TileAddress.NativeMesh == Mesh->GetRecastMesh()
		&& Mesh->GetNavMeshTileXY(FNavTileRef(TileAddress.Key.Tile), X, Y, Layer);
	Mesh->FinishBatchQuery();
	return bIsCurrent;
#else
	return false;
#endif
}
