#include "March/FoliageCellMarch.h"
#include "Geometry/FoliageIntersections.h"
#include "Grid/FoliageGridIndex.h"
#include "Grid/FoliageSnapshotStorage.h"
#include "March/FoliageDda.h"
#include "Profiling/FoliageInsights.h"

namespace Nexus::Foliage
{
FFoliageCellMarch::FFoliageCellMarch(const FFoliageSnapshotStorage& Storage, const FFoliageSegment& Segment,
	const FFoliageMarchConfig& Config, FTransmittanceResult& Result) noexcept
	: Storage(Storage), Segment(Segment), Config(Config), Result(Result)
{
}

bool FFoliageCellMarch::ApplyRegional(
	const FFoliageTile* Tile, const FFoliageInterval I, const bool bIsFallback) noexcept
{
	NEXUS_FOLIAGE_DETAIL_IF(NexusFoliage_RegionalFallback, bIsFallback);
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
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_EllipsoidIntersections);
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
		const std::size_t Slot = Instance % ChordCacheSize;
		const std::uint64_t Bit = std::uint64_t{1} << Slot;
		FFoliageChordCacheEntry& Entry = Chords[Slot];
		// Avoid clearing the chord payload for queries that touch few placements.
		if ((ValidChords & Bit) == 0 || Entry.InstanceIndex != Instance)
		{
			Entry.Chord = FFoliageIntersections::PrepareChord(P, Profile, Segment);
			Entry.InstanceIndex = Instance;
			ValidChords |= Bit;
		}
		if (Entry.Chord.bHasHit)
		{
			const double Depth = FFoliageIntersections::ChordDepth(Entry.Chord, Profile, I);
			Result.OpticalDepth += Depth * Segment.Length * P.DensityMultiplier;
		}
	}
	return true;
}

bool FFoliageCellMarch::Integrate(
	const FFoliageCellCoord& Coord, const ETransmittanceTier Tier, const FFoliageInterval I) noexcept
{
	const bool bIsRegional = Tier == ETransmittanceTier::Regional;
	const FFoliageTile* Tile;
	{
		NEXUS_FOLIAGE_DETAIL(NexusFoliage_TileLookup);
		Tile = bIsRegional ? FFoliageGridIndex::FindTileAt(Storage, Coord.X, Coord.Y)
						   : FFoliageGridIndex::FindTile(Storage, Coord);
	}
	if (bIsRegional || Tile == nullptr || !Tile->bIsLoaded)
	{
		return ApplyRegional(Tile, I, !bIsRegional);
	}
	const FFoliageCell* Cell;
	{
		NEXUS_FOLIAGE_DETAIL(NexusFoliage_CellLookup);
		Cell = FFoliageGridIndex::FindCell(Storage, Coord);
	}
	if (Cell == nullptr)
	{
		return true;
	}
	if (Tier == ETransmittanceTier::Far && Storage.bHasFarCellAverages)
	{
		NEXUS_FOLIAGE_DETAIL(NexusFoliage_FarCellAverage);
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
