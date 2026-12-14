#pragma once

#include <cstddef>

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage;
struct FFoliageCell;
struct FFoliageCellCoord;
struct FFoliageTileCellRange;

class FFoliageDirectCells
{
public:
	static void Build(FFoliageSnapshotStorage& Storage, std::size_t AvailableBytes);
	[[nodiscard]] static const FFoliageCell* Find(const FFoliageSnapshotStorage& Storage,
		const FFoliageTileCellRange& Range, const FFoliageCellCoord& Coord) noexcept;

private:
	[[nodiscard]] static std::size_t Reserve(const FFoliageSnapshotStorage& Storage, FFoliageTileCellRange& Range,
		std::size_t Used, std::size_t Capacity) noexcept;
	[[nodiscard]] static std::size_t Offset(
		const FFoliageTileCellRange& Range, const FFoliageCellCoord& Coord) noexcept;
};
}
