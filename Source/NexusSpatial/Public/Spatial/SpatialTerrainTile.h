#pragma once

#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"
#include "Spatial/SpatialTerrainCell.h"
#include "Spatial/SpatialTerrainGrid.h"
#include "Spatial/SpatialTerrainSample.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <span>

namespace Nexus::Spatial
{
class FSpatialTerrainTile;
using FSpatialTerrainLease = RuntimeSupport::TShared<const FSpatialTerrainTile>;

class NEXUSSPATIAL_API FSpatialTerrainTile
{
	class FConstructionToken
	{
		friend class FSpatialTerrainTile;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FSpatialTerrainTile(FConstructionToken) noexcept;
	[[nodiscard]] const FSpatialRevision& GetSource() const noexcept { return Source; }
	[[nodiscard]] const FSpatialTerrainGrid& GetGrid() const noexcept { return Grid; }
	[[nodiscard]] std::uint64_t GetContentId() const noexcept { return ContentId; }
	[[nodiscard]] std::span<const FSpatialTerrainCell> GetCells() const noexcept { return {Cells.data(), Cells.size()}; }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return {Bytes.data(), Bytes.size()}; }

	// The lease must outlive the returned cell. An in-domain hole has bHasHeight=false.
	[[nodiscard]] const FSpatialTerrainCell* FindCell(double X, double Y) const noexcept;
	// Computation and all fallible allocations complete before replacing Out.
	[[nodiscard]] static ESpatialStatus Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
		std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept;

private:
	static constexpr std::size_t HeaderBytes = 82;
	static constexpr std::size_t CellBytes = 34;
	void Encode() noexcept;

	FSpatialRevision Source;
	FSpatialTerrainGrid Grid;
	RuntimeSupport::FBuffer<FSpatialTerrainCell> Cells;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	std::uint64_t ContentId = 0;
};
}
