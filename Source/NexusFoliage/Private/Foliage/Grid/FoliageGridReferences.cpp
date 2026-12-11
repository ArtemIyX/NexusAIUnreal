#include "Grid/FoliageGridReferences.h"
#include "Cooked/FoliageCookRecords.h"
#include "Geometry/FoliageGeometry.h"
#include "Grid/FoliageGridIndex.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace Nexus::Foliage
{
bool FFoliageGridReferences::GetRange(
	const FFoliageSnapshotStorage& S, const std::size_t Index, FFoliageCellRange& Range) noexcept
{
	const FFoliagePlacement& Placement = S.Scene.Placements[Index];
	const FFoliageVector Extent = FFoliageGeometry::Extent(Placement, S.Scene.Profiles[S.PreparedInstances[Index].ProfileIndex]);
	const FFoliageVector& Centre = Placement.CentreMetres;
	const FFoliageVector First = FFoliageGeometry::Subtract(Centre, Extent);
	const FFoliageVector Last{Centre.X + Extent.X, Centre.Y + Extent.Y, Centre.Z + Extent.Z};
	if (!FFoliageGeometry::IsPosition(First) || !FFoliageGeometry::IsPosition(Last))
	{
		return false;
	}
	Range = {FFoliageGridIndex::GetCoord(First, S.CellSize), FFoliageGridIndex::GetCoord(Last, S.CellSize)};
	return true;
}

bool FFoliageGridReferences::CountRange(const FFoliageCellRange& Range, std::size_t& Remaining) noexcept
{
	const std::size_t X = static_cast<std::size_t>(Range.Last.X - Range.First.X) + 1;
	const std::size_t Y = static_cast<std::size_t>(Range.Last.Y - Range.First.Y) + 1;
	const std::size_t Z = static_cast<std::size_t>(Range.Last.Z - Range.First.Z) + 1;
	if (X > Remaining / Y / Z)
	{
		return false;
	}
	Remaining -= X * Y * Z;
	return true;
}

std::size_t FFoliageGridReferences::GetDirectionGroup(
	const FFoliageSnapshotStorage& S, const std::size_t Index, const std::size_t ProfileIndex) noexcept
{
	if (Index == 0 || S.PreparedInstances[Index - 1].ProfileIndex != ProfileIndex)
	{
		return Index;
	}
	const FFoliagePlacement& Previous = S.Scene.Placements[Index - 1];
	const FFoliagePlacement& Current = S.Scene.Placements[Index];
	// The chord direction depends on profile radii and the placement frame, independent of translation.
	if (std::memcmp(&Previous.Scale, &Current.Scale, sizeof(Current.Scale)) != 0
		|| std::memcmp(&Previous.Rotation, &Current.Rotation, sizeof(Current.Rotation)) != 0)
	{
		return Index;
	}
	return S.PreparedInstances[Index - 1].DirectionGroup;
}

EFoliageBuildStatus FFoliageGridReferences::Preflight(FFoliageSnapshotStorage& S, std::size_t& Remaining) noexcept
{
	for (std::size_t Index = 0; Index < S.Scene.Placements.size(); ++Index)
	{
		FFoliageProfile Key;
		Key.Key = S.Scene.Placements[Index].ProfileKey;
		const RuntimeSupport::FBuffer<FFoliageProfile>::const_iterator Profile =
			std::lower_bound(S.Scene.Profiles.cbegin(), S.Scene.Profiles.cend(), Key, FFoliageCookRecords::ProfileLess);
		const std::size_t ProfileIndex = static_cast<std::size_t>(Profile - S.Scene.Profiles.cbegin());
		S.PreparedInstances[Index] = {ProfileIndex, GetDirectionGroup(S, Index, ProfileIndex)};

		FFoliageCellRange Range;
		if (!GetRange(S, Index, Range))
		{
			return EFoliageBuildStatus::InvalidInput;
		}
		if (!CountRange(Range, Remaining))
		{
			return EFoliageBuildStatus::Capacity;
		}
	}
	return EFoliageBuildStatus::Ready;
}

void FFoliageGridReferences::AddColumn(FFoliageSnapshotStorage& S, const FFoliageCellRange& Range,
	const FFoliageCellCoord& Column, const std::size_t Index)
{
	const FFoliageTile* Tile = FFoliageGridIndex::FindTile(S, Column);
	if (Tile == nullptr || !Tile->bIsLoaded)
	{
		return;
	}
	const std::uint32_t TileIndex = static_cast<std::uint32_t>(Tile - S.Scene.Tiles.data());
	for (std::int32_t Z = Range.First.Z; Z <= Range.Last.Z; ++Z)
	{
		S.References.push_back({{Column.X, Column.Y, Z}, TileIndex, Index});
	}
}

void FFoliageGridReferences::AddRange(
	FFoliageSnapshotStorage& S, const FFoliageCellRange& Range, const std::size_t Index)
{
	for (std::int32_t X = Range.First.X; X <= Range.Last.X; ++X)
	{
		for (std::int32_t Y = Range.First.Y; Y <= Range.Last.Y; ++Y)
		{
			AddColumn(S, Range, {X, Y, 0}, Index);
		}
	}
}

void FFoliageGridReferences::AddReferences(FFoliageSnapshotStorage& S)
{
	for (std::size_t Index = 0; Index < S.Scene.Placements.size(); ++Index)
	{
		FFoliageCellRange Range;
		if (GetRange(S, Index, Range))
		{
			AddRange(S, Range, Index);
		}
	}
	std::sort(S.References.begin(), S.References.end(), FFoliageGridIndex::ReferenceLess);
}

std::size_t FFoliageGridReferences::CountCells(const FFoliageSnapshotStorage& S) noexcept
{
	std::size_t Count = 0;
	for (std::size_t Index = 0; Index < S.References.size(); ++Index)
	{
		if (Index == 0 || S.References[Index - 1].Coord != S.References[Index].Coord)
		{
			++Count;
		}
	}
	return Count;
}

void FFoliageGridReferences::AddCells(FFoliageSnapshotStorage& S)
{
	std::size_t First = 0;
	while (First < S.References.size())
	{
		const FFoliageCellCoord Coord = S.References[First].Coord;
		std::size_t End = First + 1;
		while (End < S.References.size() && S.References[End].Coord == Coord)
		{
			++End;
		}
		FFoliageCell Cell{Coord, First, End - First};
		if (S.bHasFarCellAverages)
		{
			Cell.AverageSigma = ComputeAverage(S, Cell);
		}
		FFoliageTileCellRange& TileRange = S.TileCellRanges[S.References[First].TileIndex];
		if (TileRange.Count == 0)
		{
			TileRange.First = S.Cells.size();
		}
		++TileRange.Count;
		S.Cells.push_back(Cell);
		First = End;
	}
}

double FFoliageGridReferences::ComputeAverage(const FFoliageSnapshotStorage& S, const FFoliageCell& Cell) noexcept
{
	double Sigma = 0.0;
	for (std::size_t Ref = Cell.First; Ref < Cell.First + Cell.Count; ++Ref)
	{
		Sigma += SampleInstance(S, Cell.Coord, S.References[Ref].InstanceIndex);
	}
	return Sigma;
}

double FFoliageGridReferences::SampleInstance(
	const FFoliageSnapshotStorage& S, const FFoliageCellCoord& Cell, const std::size_t Index) noexcept
{
	constexpr double Offsets[] = {0.25, 0.75};
	constexpr double Weight = 0.125;
	double Sigma = 0.0;
	const FFoliagePlacement& Placement = S.Scene.Placements[Index];
	const FFoliageProfile& Profile = S.Scene.Profiles[S.PreparedInstances[Index].ProfileIndex];
	for (const double X : Offsets)
	{
		for (const double Y : Offsets)
		{
			for (const double Z : Offsets)
			{
				const FFoliageVector Point{(Cell.X + X) * S.CellSize, (Cell.Y + Y) * S.CellSize, (Cell.Z + Z) * S.CellSize};
				Sigma += FFoliageGeometry::SampleDensity(Placement, Profile, Point) * Weight;
			}
		}
	}
	return Sigma;
}

EFoliageBuildStatus FFoliageGridReferences::Build(const FFoliageGridConfig& C, FFoliageSnapshotStorage& S)
{
	const std::size_t Free = C.MaxSnapshotBytes - S.Stats.ReservedBytes;
	const std::size_t ReferenceLimit = std::min(C.MaxReferences, Free / sizeof(FFoliageCellReference));
	std::size_t Remaining = ReferenceLimit;
	const EFoliageBuildStatus Status = Preflight(S, Remaining);
	if (Status != EFoliageBuildStatus::Ready)
	{
		return Status;
	}
	if (!S.References.TryReserve(ReferenceLimit - Remaining))
	{
		return EFoliageBuildStatus::Capacity;
	}
	AddReferences(S);
	const std::size_t CellCount = CountCells(S);
	if (S.References.capacity() > Free / sizeof(FFoliageCellReference))
	{
		return EFoliageBuildStatus::Capacity;
	}
	const std::size_t FreeForCells = Free - S.References.capacity() * sizeof(FFoliageCellReference);
	if (CellCount > C.MaxCells || CellCount > FreeForCells / sizeof(FFoliageCell))
	{
		return EFoliageBuildStatus::Capacity;
	}
	if (!S.Cells.TryReserve(CellCount))
	{
		return EFoliageBuildStatus::Capacity;
	}
	AddCells(S);
	return EFoliageBuildStatus::Ready;
}
}
