#pragma once

#include "Foliage/Data/Structs/FoliageMarchConfig.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include "Foliage/Data/Enums/TransmittanceTier.h"
#include "Geometry/FoliageChordDirection.h"
#include "Geometry/FoliageInterval.h"
#include "Geometry/FoliageSegment.h"
#include "Grid/FoliageCellCoord.h"
#include "March/FoliageChordCacheEntry.h"
#include "March/FoliageTileCursor.h"
#include <array>
#include <cstdint>
#include <limits>

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage;
struct FFoliageCell;
struct FFoliageProfile;
struct FFoliageTile;

class FFoliageCellMarch
{
public:
	FFoliageCellMarch(const FFoliageSnapshotStorage& Storage, const FFoliageSegment& Segment,
		const FFoliageMarchConfig& Config, FTransmittanceResult& Result) noexcept;
	[[nodiscard]] bool Run(ETransmittanceTier Tier) noexcept;

private:
	[[nodiscard]] const FFoliageTile* ResolveTile(const FFoliageCellCoord& Coord) noexcept;
	[[nodiscard]] bool Integrate(const FFoliageCellCoord& Coord, ETransmittanceTier Tier, FFoliageInterval I) noexcept;
	[[nodiscard]] bool ApplyRegional(const FFoliageTile* Tile, FFoliageInterval I, bool bIsFallback) noexcept;
	[[nodiscard]] bool ApplyAnalytic(const FFoliageCell& Cell, FFoliageInterval I) noexcept;
	[[nodiscard]] double IntegrateChord(const FFoliageChordCacheEntry& Entry, const FFoliageInterval& Interval) const noexcept;
	void FillChord(FFoliageChordCacheEntry& Entry, std::size_t Instance) noexcept;
	[[nodiscard]] bool TryFillChordPacket(std::size_t Instance, const FFoliageProfile& Profile) noexcept;

	const FFoliageSnapshotStorage& Storage;
	const FFoliageSegment& Segment;
	const FFoliageMarchConfig& Config;
	FTransmittanceResult& Result;
	static constexpr std::size_t ChordCacheSize = std::numeric_limits<std::uint64_t>::digits;
	std::array<FFoliageChordCacheEntry, ChordCacheSize> Chords;
	std::uint64_t ValidChords = 0;
	FFoliageTileCursor TileCursor;
	std::size_t DirectionGroup = std::numeric_limits<std::size_t>::max();
	FFoliageChordDirection Direction;
};
}
