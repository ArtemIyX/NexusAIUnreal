#pragma once

#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialTerrainArtifactCodec.h"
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
class FSpatialTerrainPublicationPool;
using FSpatialTerrainLease = RuntimeSupport::TShared<const FSpatialTerrainTile>;

class NEXUSSPATIAL_API FSpatialTerrainTile
{
	class FConstructionToken
	{
		friend class FSpatialTerrainTile;
		friend class FSpatialTerrainPublicationPool;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FSpatialTerrainTile(FConstructionToken) noexcept;
	[[nodiscard]] const FSpatialRevision& GetSource() const noexcept { return Source; }
	[[nodiscard]] const FSpatialTerrainGrid& GetGrid() const noexcept { return Grid; }
	[[nodiscard]] std::uint64_t GetContentId() const noexcept { return ContentId; }
	[[nodiscard]] std::span<const FSpatialTerrainCell> GetCells() const noexcept { return {Cells.data(), Cells.size()}; }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return {Bytes.data(), Bytes.size()}; }
	// Includes this object and actual buffer capacities, excluding a shared ownership control.
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	// The lease must outlive the returned cell. An in-domain hole has bHasHeight=false.
	[[nodiscard]] const FSpatialTerrainCell* FindCell(double X, double Y) const noexcept;
	// Computation and all fallible allocations complete before replacing Out.
	[[nodiscard]] static ESpatialStatus Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
		std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept;

private:
	friend class FSpatialTerrainPublicationPool;
	[[nodiscard]] static ESpatialStatus ValidateInput(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
		std::span<const FSpatialTerrainSample> Samples, std::size_t& OutCount) noexcept;
	[[nodiscard]] bool ReserveStorage(std::size_t Count) noexcept;
	void BuildInto(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
		std::span<const FSpatialTerrainSample> Samples) noexcept;

	static constexpr std::size_t HeaderBytes = FSpatialTerrainArtifactCodec::HeaderBytes;
	static constexpr std::size_t CellBytes = FSpatialTerrainArtifactCodec::CellBytes;
	void Encode() noexcept;

	FSpatialRevision Source;
	FSpatialTerrainGrid Grid;
	RuntimeSupport::FBuffer<FSpatialTerrainCell> Cells;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	std::uint64_t ContentId = 0;
};
}
