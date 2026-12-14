#pragma once

#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"
#include "Spatial/SpatialTerrainCell.h"
#include "Spatial/SpatialTerrainGrid.h"
#include <span>

namespace Nexus::Spatial
{
struct NEXUSSPATIAL_API FSpatialTerrainArtifactView
{
	FSpatialRevision Source;
	FSpatialTerrainGrid Grid;
	std::uint64_t ContentId = 0;
	std::span<const FSpatialTerrainCell> Cells;

	[[nodiscard]] const FSpatialTerrainCell* FindCell(double X, double Y) const noexcept;
};

class NEXUSSPATIAL_API FSpatialTerrainArtifactCodec
{
public:
	static constexpr std::size_t HeaderBytes = 82;
	static constexpr std::size_t CellBytes = 34;
	static constexpr std::size_t MaxEncodedBytes = HeaderBytes + CellBytes * FSpatialTerrainLimits::MaxCells;

	// All calls validate the complete immutable input without allocating. Failure preserves output.
	[[nodiscard]] static ESpatialStatus Measure(std::span<const std::byte> Bytes, std::size_t& OutCells) noexcept;
	[[nodiscard]] static ESpatialStatus Validate(std::span<const std::byte> Bytes) noexcept;
	// Success borrows Storage. Bytes must not overlap Storage or Out; overlap is rejected before any write.
	// Failure preserves every Storage element and Out, including previously borrowed views. Unused tails are untouched.
	[[nodiscard]] static ESpatialStatus DecodeInto(std::span<const std::byte> Bytes,
		std::span<FSpatialTerrainCell> Storage, FSpatialTerrainArtifactView& Out) noexcept;
};
}
