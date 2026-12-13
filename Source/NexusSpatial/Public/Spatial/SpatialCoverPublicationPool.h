#pragma once

#include "Spatial/SpatialCoverTile.h"
#include "Spatial/SpatialStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Spatial
{
struct FSpatialCoverPoolConfig
{
	std::uint32_t Slots = 32;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
};
struct FSpatialCoverPoolPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};
class FSpatialCoverWork;
// One owner serializes the pool and its work; immutable leases may cross threads.
class NEXUSSPATIAL_API FSpatialCoverPublicationPool
{
public:
	[[nodiscard]] static ESpatialStatus Measure(const FSpatialCoverPoolConfig& Config,
		FSpatialCoverPoolPreparation& Out) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialCoverPoolConfig& Config) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return !Anchors.empty(); }
	// Both measurement and retained size include this containing object.
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;
	// Includes job and active pins. Inspect external readers only after clearing every internal pin.
	[[nodiscard]] bool HasNonUniqueAnchors() const noexcept;

private:
	friend class FSpatialCoverWork;
	[[nodiscard]] ESpatialStatus Acquire(RuntimeSupport::TShared<FSpatialCoverTile>& Out) noexcept;
	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialCoverTile>> Anchors;
};
}
