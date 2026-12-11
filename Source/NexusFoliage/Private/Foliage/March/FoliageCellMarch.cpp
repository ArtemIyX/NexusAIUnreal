#include "March/FoliageCellMarch.h"
#include "Geometry/FoliageIntersections.h"
#include "Grid/FoliageGridIndex.h"
#include "Grid/FoliageSnapshotStorage.h"
#include "March/FoliageDda.h"

namespace Nexus::Foliage
{
FFoliageCellMarch::FFoliageCellMarch(const FFoliageSnapshotStorage& Storage, const FFoliageSegment& Segment,
	const FFoliageMarchConfig& Config, FTransmittanceResult& Result) noexcept
	: Storage(Storage), Segment(Segment), Config(Config), Result(Result)
{
}

bool FFoliageCellMarch::ApplyRegional(const FFoliageTile* Tile, const FFoliageInterval I, const bool bIsFallback) noexcept
{
	const std::optional<double>& Sigma =
		Tile != nullptr && Tile->RegionalSigma ? Tile->RegionalSigma : Storage.DefaultRegionalSigma;
	if (!Sigma)
	{
		Result.Status = ETransmittanceStatus::Unavailable;
		return false;
	}
	Result.OpticalDepth += *Sigma * (I.Last - I.First) * Segment.Length;
	if (bIsFallback)
	{
		Result.Status = ETransmittanceStatus::RegionalFallback;
	}
	return true;
}

bool FFoliageCellMarch::ApplyAnalytic(const FFoliageCell& Cell, const FFoliageInterval I) noexcept
{
	if (Cell.Count > Config.Budget.Intersections - Result.Work.Intersections)
	{
		Result.Status = ETransmittanceStatus::Capacity;
		return false;
	}
	Result.Work.Intersections += Cell.Count;
	for (std::size_t Index = Cell.First; Index < Cell.First + Cell.Count; ++Index)
	{
		const std::size_t Instance = Storage.References[Index].InstanceIndex;
		const FFoliagePlacement& P = Storage.Scene.Placements[Instance];
		const FFoliageProfile& Profile = Storage.Scene.Profiles[Storage.ProfileIndices[Instance]];
		Result.OpticalDepth += FFoliageIntersections::InstanceDepth(P, Profile, Segment, I);
	}
	return true;
}

bool FFoliageCellMarch::Integrate(
	const FFoliageCellCoord& Coord, const ETransmittanceTier Tier, const FFoliageInterval I) noexcept
{
	if (Tier == ETransmittanceTier::Regional)
	{
		return ApplyRegional(FFoliageGridIndex::FindTileAt(Storage, Coord.X, Coord.Y), I, false);
	}
	const FFoliageTile* Tile = FFoliageGridIndex::FindTile(Storage, Coord);
	if (Tile == nullptr || !Tile->bIsLoaded)
	{
		return ApplyRegional(Tile, I, true);
	}
	const FFoliageCell* Cell = FFoliageGridIndex::FindCell(Storage, Coord);
	if (Cell == nullptr)
	{
		return true;
	}
	if (Tier == ETransmittanceTier::Far && Storage.bHasFarCellAverages)
	{
		Result.OpticalDepth += Cell->AverageSigma * (I.Last - I.First) * Segment.Length;
		return true;
	}
	return ApplyAnalytic(*Cell, I);
}

bool FFoliageCellMarch::Run(const ETransmittanceTier Tier) noexcept
{
	const bool bIsRegional = Tier == ETransmittanceTier::Regional;
	FFoliageDda Dda(Segment, Storage.CellSize, bIsRegional ? Storage.TileSide : 0);
	double First = 0.0;
	while (First < 1.0)
	{
		const double Last = Dda.Next();
		if (Last <= First)
		{
			// A negative ray starting on a face can discard one such crossing per axis.
			Dda.Advance(Last);
			continue;
		}
		if (Result.Work.Cells == Config.Budget.Cells)
		{
			Result.Status = ETransmittanceStatus::Capacity;
			return false;
		}
		++Result.Work.Cells;
		if (!Integrate(Dda.GetCoord(), Tier, {First, Last}))
		{
			return false;
		}
		First = Last;
		Dda.Advance(Last);
	}
	return true;
}
}
