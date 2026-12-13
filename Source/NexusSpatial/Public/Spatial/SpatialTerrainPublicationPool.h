#pragma once

#include "Spatial/SpatialTerrainTile.h"

#include <cstddef>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialTerrainPoolConfig
{
	std::uint32_t Slots = 32;
	std::uint32_t MaxCells = FSpatialTerrainLimits::MaxCells;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
};

struct FSpatialTerrainPoolPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};

// One serialized owner; published immutable leases may be read and finally released on arbitrary threads.
class NEXUSSPATIAL_API FSpatialTerrainPublicationPool
{
public:
	FSpatialTerrainPublicationPool() noexcept = default;
	FSpatialTerrainPublicationPool(const FSpatialTerrainPublicationPool&) = delete;
	FSpatialTerrainPublicationPool& operator=(const FSpatialTerrainPublicationPool&) = delete;
	FSpatialTerrainPublicationPool(FSpatialTerrainPublicationPool&&) = delete;
	FSpatialTerrainPublicationPool& operator=(FSpatialTerrainPublicationPool&&) = delete;

	[[nodiscard]] static ESpatialStatus Measure(
		const FSpatialTerrainPoolConfig& Config, FSpatialTerrainPoolPreparation& Out) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialTerrainPoolConfig& Config) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return bPrepared; }
	// Both measurement and actual storage include this owner and shared tile controls, excluding allocator metadata.
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;
	// Includes internal job/active pins. Call after releasing those pins to identify external readers.
	[[nodiscard]] bool HasNonUniqueAnchors() const noexcept;
	// Failure preserves Out. A retained Out is a reader and cannot be overwritten in place.
	[[nodiscard]] ESpatialStatus Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Grid,
		std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept;

private:
	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialTerrainTile>> Anchors;
	std::uint32_t MaxCells = 0;
	bool bPrepared = false;
};
}
