#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "Foliage/Data/Structs/FoliageGridConfig.h"
#include "Grid/FoliageCell.h"
#include "Grid/FoliageCellRange.h"

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage;

class FFoliageGridReferences
{
public:
	[[nodiscard]] static EFoliageBuildStatus Build(const FFoliageGridConfig& Config, FFoliageSnapshotStorage& Storage);

private:
	[[nodiscard]] static bool GetRange(const FFoliageSnapshotStorage& Storage, std::size_t Index,
		FFoliageCellRange& Range) noexcept;
	[[nodiscard]] static bool CountRange(const FFoliageCellRange& Range, std::size_t& Remaining) noexcept;
	[[nodiscard]] static std::size_t GetDirectionGroup(
		const FFoliageSnapshotStorage& Storage, std::size_t Index, std::size_t ProfileIndex) noexcept;
	[[nodiscard]] static EFoliageBuildStatus Preflight(FFoliageSnapshotStorage& Storage, std::size_t& Remaining) noexcept;
	static void AddRange(FFoliageSnapshotStorage& Storage, const FFoliageCellRange& Range, std::size_t Index);
	static void AddColumn(FFoliageSnapshotStorage& Storage, const FFoliageCellRange& Range,
		const FFoliageCellCoord& Column, std::size_t Index);
	static void AddReferences(FFoliageSnapshotStorage& Storage);
	[[nodiscard]] static std::size_t CountCells(const FFoliageSnapshotStorage& Storage) noexcept;
	static void AddCells(FFoliageSnapshotStorage& Storage);
	[[nodiscard]] static double ComputeAverage(const FFoliageSnapshotStorage& Storage, const FFoliageCell& Cell) noexcept;
	[[nodiscard]] static double SampleInstance(const FFoliageSnapshotStorage& Storage,
		const FFoliageCellCoord& Cell, std::size_t Index) noexcept;
};
}
