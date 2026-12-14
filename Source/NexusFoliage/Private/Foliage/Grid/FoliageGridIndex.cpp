#include "Grid/FoliageGridIndex.h"
#include "Cooked/FoliageCookRecords.h"
#include "Grid/FoliageDirectCells.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace Nexus::Foliage
{
FFoliageCellCoord FFoliageGridIndex::GetCoord(
	const FFoliageVector& Position, const double CellSize, const std::int32_t Stride) noexcept
{
	return {GetIndex(Position.X, CellSize, Stride), GetIndex(Position.Y, CellSize, Stride),
		GetIndex(Position.Z, CellSize, Stride)};
}

double FFoliageGridIndex::GetFace(
	const std::int32_t Index, const double CellSize, const std::int32_t Stride) noexcept
{
	return static_cast<double>(static_cast<std::int64_t>(Index) * Stride) * CellSize;
}

std::int32_t FFoliageGridIndex::GetIndex(
	const double Position, const double CellSize, const std::int32_t Stride) noexcept
{
	const std::int32_t Estimate = static_cast<std::int32_t>(std::floor(Position / (CellSize * Stride)));
	// Division can round across a represented face. Classify with the same boundaries as traversal.
	if (Position < GetFace(Estimate, CellSize, Stride))
	{
		return Estimate - 1;
	}
	if (Position >= GetFace(Estimate + 1, CellSize, Stride))
	{
		return Estimate + 1;
	}
	return Estimate;
}

std::int32_t FFoliageGridIndex::GetTileCoord(const std::int32_t Coord, const std::int32_t Side) noexcept
{
	const std::int32_t Quotient = Coord / Side;
	return Coord % Side < 0 ? Quotient - 1 : Quotient;
}

const FFoliageTile* FFoliageGridIndex::FindTile(
	const FFoliageSnapshotStorage& Storage, const FFoliageCellCoord& Coord) noexcept
{
	return FindTileAt(Storage, GetTileCoord(Coord.X, Storage.TileSide), GetTileCoord(Coord.Y, Storage.TileSide));
}

const FFoliageTile* FFoliageGridIndex::FindTileAt(
	const FFoliageSnapshotStorage& Storage, const std::int32_t X, const std::int32_t Y) noexcept
{
	const FFoliageTile Key{X, Y};
	const RuntimeSupport::FBuffer<FFoliageTile>& Tiles = Storage.Scene.Tiles;
	const RuntimeSupport::FBuffer<FFoliageTile>::const_iterator Found =
		std::lower_bound(Tiles.begin(), Tiles.end(), Key, FFoliageCookRecords::TileLess);
	return Found != Tiles.end() && Found->X == Key.X && Found->Y == Key.Y ? &*Found : nullptr;
}

const FFoliageCell* FFoliageGridIndex::FindCell(
	const FFoliageSnapshotStorage& Storage, const FFoliageTile& Tile, const FFoliageCellCoord& Coord) noexcept
{
	const std::size_t TileIndex = static_cast<std::size_t>(&Tile - Storage.Scene.Tiles.data());
	const FFoliageTileCellRange& Range = Storage.TileCellRanges[TileIndex];
	if (Range.Count == 0)
	{
		return nullptr;
	}
	if (Range.DirectSize.X != 0)
	{
		return FFoliageDirectCells::Find(Storage, Range, Coord);
	}
	const FFoliageCell* const First = Storage.Cells.data() + Range.First;
	const FFoliageCell* const End = First + Range.Count;
	const FFoliageCell* const Found = std::lower_bound(First, End, FFoliageCell{Coord}, CellLess);
	return Found != End && Found->Coord == Coord ? Found : nullptr;
}

bool FFoliageGridIndex::CoordLess(const FFoliageCellCoord& A, const FFoliageCellCoord& B) noexcept
{
	return std::tie(A.X, A.Y, A.Z) < std::tie(B.X, B.Y, B.Z);
}

bool FFoliageGridIndex::CellLess(const FFoliageCell& A, const FFoliageCell& B) noexcept
{
	return CoordLess(A.Coord, B.Coord);
}

bool FFoliageGridIndex::ReferenceLess(const FFoliageCellReference& A, const FFoliageCellReference& B) noexcept
{
	if (A.TileIndex != B.TileIndex)
	{
		return A.TileIndex < B.TileIndex;
	}
	if (A.Coord == B.Coord)
	{
		return A.InstanceIndex < B.InstanceIndex;
	}
	return CoordLess(A.Coord, B.Coord);
}
}
