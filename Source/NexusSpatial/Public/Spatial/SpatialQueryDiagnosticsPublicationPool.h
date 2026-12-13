#pragma once

#include "Spatial/SpatialQueryDiagnostics.h"
#include "Spatial/SpatialStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>
#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialQueryDiagnosticsPoolConfig
{
	std::uint32_t Slots = 32;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
};

struct FSpatialQueryDiagnosticsPoolPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};

// One serialized owner; immutable results may be read and finally released on arbitrary threads.
class NEXUSSPATIAL_API FSpatialQueryDiagnosticsPublicationPool
{
public:
	FSpatialQueryDiagnosticsPublicationPool() noexcept = default;
	FSpatialQueryDiagnosticsPublicationPool(const FSpatialQueryDiagnosticsPublicationPool&) = delete;
	FSpatialQueryDiagnosticsPublicationPool& operator=(const FSpatialQueryDiagnosticsPublicationPool&) = delete;
	FSpatialQueryDiagnosticsPublicationPool(FSpatialQueryDiagnosticsPublicationPool&&) = delete;
	FSpatialQueryDiagnosticsPublicationPool& operator=(FSpatialQueryDiagnosticsPublicationPool&&) = delete;

	[[nodiscard]] static ESpatialStatus Measure(const FSpatialQueryDiagnosticsPoolConfig& Config,
		FSpatialQueryDiagnosticsPoolPreparation& Out) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialQueryDiagnosticsPoolConfig& Config) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return bPrepared; }
	// Includes this owner, anchor capacity and shared controls, excluding allocator metadata.
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;
	// Includes internal writers and retained results as well as external readers.
	[[nodiscard]] bool HasNonUniqueAnchors() const noexcept;

private:
	friend class FSpatialQueryJobData;
	[[nodiscard]] ESpatialStatus Acquire(RuntimeSupport::TShared<FSpatialQueryDiagnostics>& Out) noexcept;

	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialQueryDiagnostics>> Anchors;
	bool bPrepared = false;
};
}
