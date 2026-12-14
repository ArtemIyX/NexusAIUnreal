#pragma once

#include "Foliage/Data/Structs/FoliageTile.h"
#include "Foliage/Data/Structs/FoliageVector.h"
#include "Grid/FoliageCellRange.h"

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage;
struct FFoliageCell;
struct FFoliageCellReference;

class FFoliageGridIndex
{
public:
	[[nodiscard]] static FFoliageCellCoord GetCoord(
		const FFoliageVector& Position, double CellSize, std::int32_t Stride = 1) noexcept;
	[[nodiscard]] static double GetFace(std::int32_t Index, double CellSize, std::int32_t Stride) noexcept;
	[[nodiscard]] static std::int32_t GetTileCoord(std::int32_t Coord, std::int32_t Side) noexcept;
	[[nodiscard]] static const FFoliageTile* FindTile(
		const FFoliageSnapshotStorage& Storage, const FFoliageCellCoord& Coord) noexcept;
	[[nodiscard]] static const FFoliageTile* FindTileAt(
		const FFoliageSnapshotStorage& Storage, std::int32_t X, std::int32_t Y) noexcept;
	[[nodiscard]] static const FFoliageCell* FindCell(
		const FFoliageSnapshotStorage& Storage, const FFoliageTile& Tile, const FFoliageCellCoord& Coord) noexcept;
	[[nodiscard]] static bool ReferenceLess(const FFoliageCellReference& A, const FFoliageCellReference& B) noexcept;
	[[nodiscard]] static bool CoordLess(const FFoliageCellCoord& A, const FFoliageCellCoord& B) noexcept;

private:
	[[nodiscard]] static bool CellLess(const FFoliageCell& A, const FFoliageCell& B) noexcept;
	[[nodiscard]] static std::int32_t GetIndex(double Position, double CellSize, std::int32_t Stride) noexcept;
};
}
