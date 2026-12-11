#include "Grid/FoliageDirectCells.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>

namespace Nexus::Foliage
{
std::size_t FFoliageDirectCells::Reserve(const FFoliageSnapshotStorage& Storage, FFoliageTileCellRange& Range,
	const std::size_t Used, const std::size_t Capacity) noexcept
{
	if (Range.Count == 0 || Range.Count >= std::numeric_limits<std::uint32_t>::max() || Used == Capacity)
	{
		return 0;
	}
	FFoliageCellCoord Min = Storage.Cells[Range.First].Coord;
	FFoliageCellCoord Max = Min;
	for (std::size_t I = Range.First + 1; I < Range.First + Range.Count; ++I)
	{
		const FFoliageCellCoord& C = Storage.Cells[I].Coord;
		Min = {std::min(Min.X, C.X), std::min(Min.Y, C.Y), std::min(Min.Z, C.Z)};
		Max = {std::max(Max.X, C.X), std::max(Max.Y, C.Y), std::max(Max.Z, C.Z)};
	}
	// Grid position validation keeps coordinate differences in int32.
	const FFoliageCellCoord Size{Max.X - Min.X + 1, Max.Y - Min.Y + 1, Max.Z - Min.Z + 1};
	const std::size_t X = static_cast<std::size_t>(Size.X);
	const std::size_t Y = static_cast<std::size_t>(Size.Y);
	const std::size_t Z = static_cast<std::size_t>(Size.Z);
	if (X > (Capacity - Used) / Y / Z)
	{
		return 0;
	}
	const std::size_t Volume = X * Y * Z;
	// Keep the binary search when fewer than half of the box's cells are occupied.
	if (Volume < Range.Count || Volume - Range.Count > Range.Count)
	{
		return 0;
	}
	Range.DirectFirst = Used;
	Range.DirectMin = Min;
	Range.DirectSize = Size;
	return Volume;
}

std::size_t FFoliageDirectCells::Offset(const FFoliageTileCellRange& Range, const FFoliageCellCoord& Coord) noexcept
{
	const std::size_t X = static_cast<std::size_t>(Coord.X - Range.DirectMin.X);
	const std::size_t Y = static_cast<std::size_t>(Coord.Y - Range.DirectMin.Y);
	const std::size_t Z = static_cast<std::size_t>(Coord.Z - Range.DirectMin.Z);
	const std::size_t WidthY = static_cast<std::size_t>(Range.DirectSize.Y);
	const std::size_t WidthZ = static_cast<std::size_t>(Range.DirectSize.Z);
	return Range.DirectFirst + (X * WidthY + Y) * WidthZ + Z;
}

void FFoliageDirectCells::Build(FFoliageSnapshotStorage& Storage, const std::size_t AvailableBytes)
{
	const std::size_t Capacity = AvailableBytes / sizeof(std::uint32_t);
	std::size_t Used = 0;
	for (FFoliageTileCellRange& Range : Storage.TileCellRanges)
	{
		Used += Reserve(Storage, Range, Used, Capacity);
	}
	std::vector<std::uint32_t> Lookup;
	try
	{
		Lookup.resize(Used);
	}
	catch (const std::bad_alloc&)
	{
	}
	catch (const std::length_error&)
	{
	}
	if (Lookup.size() != Used || Lookup.capacity() > Capacity)
	{
		for (FFoliageTileCellRange& Range : Storage.TileCellRanges)
		{
			Range.DirectSize = {};
		}
		return;
	}
	for (const FFoliageTileCellRange& Range : Storage.TileCellRanges)
	{
		if (Range.DirectSize.X == 0)
		{
			continue;
		}
		for (std::size_t I = 0; I < Range.Count; ++I)
		{
			Lookup[Offset(Range, Storage.Cells[Range.First + I].Coord)] = static_cast<std::uint32_t>(I + 1);
		}
	}
	Storage.DirectCells.swap(Lookup);
}

const FFoliageCell* FFoliageDirectCells::Find(
	const FFoliageSnapshotStorage& Storage, const FFoliageTileCellRange& Range, const FFoliageCellCoord& Coord) noexcept
{
	const std::uint32_t X = static_cast<std::uint32_t>(Coord.X - Range.DirectMin.X);
	const std::uint32_t Y = static_cast<std::uint32_t>(Coord.Y - Range.DirectMin.Y);
	const std::uint32_t Z = static_cast<std::uint32_t>(Coord.Z - Range.DirectMin.Z);
	if (X >= static_cast<std::uint32_t>(Range.DirectSize.X) || Y >= static_cast<std::uint32_t>(Range.DirectSize.Y)
		|| Z >= static_cast<std::uint32_t>(Range.DirectSize.Z))
	{
		return nullptr;
	}
	const std::uint32_t Local = Storage.DirectCells[Offset(Range, Coord)];
	return Local == 0 ? nullptr : Storage.Cells.data() + Range.First + (Local - 1);
}
}
