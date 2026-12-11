#include "March/FoliageCellMarch.h"
#include "Geometry/FoliageChordPacket.h"
#include "Geometry/FoliageIntersections.h"
#include "Grid/FoliageGridIndex.h"
#include "Grid/FoliageSnapshotStorage.h"
#include "March/FoliageDda.h"
#include "Profiling/FoliageInsights.h"
#include <algorithm>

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

#if defined(_MSC_VER)
__forceinline
#endif
void FFoliageCellMarch::FillChord(FFoliageChordCacheEntry& Entry, const std::size_t Instance) noexcept
{
	const FFoliagePlacement& Placement = Storage.Scene.Placements[Instance];
	const FFoliagePreparedInstance& Prepared = Storage.PreparedInstances[Instance];
	const FFoliageProfile& Profile = Storage.Scene.Profiles[Prepared.ProfileIndex];
	if (DirectionGroup != Prepared.DirectionGroup)
	{
		Direction = FFoliageIntersections::PrepareDirection(Placement, Profile, Segment.Delta);
		DirectionGroup = Prepared.DirectionGroup;
	}
	if (TryFillChordPacket(Instance, Profile))
	{
		return;
	}
	Entry = {Instance, FFoliageIntersections::PrepareChord(Placement, Profile, Segment.From, Direction),
		Profile.SigmaLow, Profile.SigmaHigh, Placement.DensityMultiplier};
}

bool FFoliageCellMarch::TryFillChordPacket(const std::size_t Instance, const FFoliageProfile& Profile) noexcept
{
	constexpr std::size_t Width = FFoliageChordPacket::Width;
	static_assert(ChordCacheSize % Width == 0);
	// Contiguous groups fill matching cache slots without changing the order of per-cell contributions.
	const std::size_t First = Instance - Instance % Width;
	if (!Direction.bHasNativeFma || !Direction.bIsIdentity || Direction.Length <= 0.0
		|| Storage.PreparedInstances.size() - First < Width
		|| Storage.PreparedInstances[First].DirectionGroup != DirectionGroup
		|| Storage.PreparedInstances[First + Width - 1].DirectionGroup != DirectionGroup)
	{
		return false;
	}
	const std::span<const FFoliagePlacement, Width> Placements(Storage.Scene.Placements.data() + First, Width);
	const std::array<FFoliageRayChord, Width> Packet = FFoliageChordPacket::Solve(Placements, Profile, Segment.From, Direction);
	const std::size_t BaseSlot = First % ChordCacheSize;
	for (std::size_t Lane = 0; Lane < Width; ++Lane)
	{
		Chords[BaseSlot + Lane] = {First + Lane, Packet[Lane], Profile.SigmaLow, Profile.SigmaHigh,
			Placements[Lane].DensityMultiplier};
	}
	ValidChords |= ((std::uint64_t{1} << Width) - 1) << BaseSlot;
	return true;
}

#if defined(_MSC_VER)
__forceinline
#endif
double FFoliageCellMarch::IntegrateChord(
	const FFoliageChordCacheEntry& Entry, const FFoliageInterval& Interval) const noexcept
{
	const FFoliageRayChord& Chord = Entry.Chord;
	const double First = std::max(Interval.First, Chord.First);
	const double Last = std::min(Interval.Last, Chord.Last);
	if (!(First < Last))
	{
		return 0.0;
	}
	const double Length = Last - First;
	double Low = Chord.bIsBelowSplit ? Length : 0.0;
	if (Chord.HeightDirection != 0)
	{
		const double Split = std::clamp(Chord.Split, First, Last);
		Low = Chord.HeightDirection > 0 ? Split - First : Last - Split;
	}
	const double High = Length - Low;
	return (Low * Entry.SigmaLow + High * Entry.SigmaHigh) * Segment.Length * Entry.DensityMultiplier;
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
		const std::size_t Slot = Instance % ChordCacheSize;
		const std::uint64_t Bit = std::uint64_t{1} << Slot;
		FFoliageChordCacheEntry& Entry = Chords[Slot];
		// Avoid clearing the chord payload for queries that touch few placements.
		if ((ValidChords & Bit) == 0 || Entry.InstanceIndex != Instance)
		{
			FillChord(Entry, Instance);
			ValidChords |= Bit;
		}
		if (Entry.Chord.bHasHit)
		{
			Result.OpticalDepth += IntegrateChord(Entry, I);
		}
	}
	return true;
}

const FFoliageTile* FFoliageCellMarch::ResolveTile(const FFoliageCellCoord& Coord) noexcept
{
	if (Coord.X >= TileCursor.FirstX && Coord.X < TileCursor.LastX
		&& Coord.Y >= TileCursor.FirstY && Coord.Y < TileCursor.LastY)
	{
		return TileCursor.Tile;
	}
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_TileLookup);
	const std::int32_t X = FFoliageGridIndex::GetTileCoord(Coord.X, Storage.TileSide);
	const std::int32_t Y = FFoliageGridIndex::GetTileCoord(Coord.Y, Storage.TileSide);
	const std::int64_t FirstX = static_cast<std::int64_t>(X) * Storage.TileSide;
	const std::int64_t FirstY = static_cast<std::int64_t>(Y) * Storage.TileSide;
	TileCursor = {FFoliageGridIndex::FindTileAt(Storage, X, Y), FirstX, FirstX + Storage.TileSide,
		FirstY, FirstY + Storage.TileSide};
	return TileCursor.Tile;
}

bool FFoliageCellMarch::Integrate(
	const FFoliageCellCoord& Coord, const ETransmittanceTier Tier, const FFoliageInterval I) noexcept
{
	if (Tier == ETransmittanceTier::Regional)
	{
		const FFoliageTile* Tile;
		{
			NEXUS_FOLIAGE_DETAIL(NexusFoliage_TileLookup);
			Tile = FFoliageGridIndex::FindTileAt(Storage, Coord.X, Coord.Y);
		}
		return ApplyRegional(Tile, I, false);
	}
	const FFoliageTile* const Tile = ResolveTile(Coord);
	if (Tile == nullptr || !Tile->bIsLoaded)
	{
		return ApplyRegional(Tile, I, true);
	}
	const FFoliageCell* Cell;
	{
		NEXUS_FOLIAGE_DETAIL(NexusFoliage_CellLookup);
		Cell = FFoliageGridIndex::FindCell(Storage, *Tile, Coord);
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
