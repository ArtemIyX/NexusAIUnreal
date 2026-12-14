#pragma once

#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialLimits.h"

namespace Nexus::Spatial
{
// Load's candidate heap excludes caller bytes, previous leases and allocator bookkeeping.
struct FSpatialNavSourceCapacity
{
	FSpatialRevision Revision;
	std::uint32_t BoundaryCount = 0;
	std::size_t CanonicalBytes = 0, RetainedBytes = 0, ColdPeakBytes = 0, AllocationCount = 0;
};
class NEXUSSPATIAL_API FSpatialNavSourceCodec final
{
public:
	static constexpr std::size_t HeaderBytes = 50;
	static constexpr std::size_t BoundaryBytes = 65;
	static constexpr std::size_t MaxBoundaryCount = FSpatialLimits::MaxBoundaries < FSpatialLimits::MaxNavBytes / sizeof(FSpatialBoundary)
		? FSpatialLimits::MaxBoundaries : FSpatialLimits::MaxNavBytes / sizeof(FSpatialBoundary);
	static constexpr std::size_t MaxEncodedBytes = HeaderBytes + BoundaryBytes * MaxBoundaryCount;
	// Explicit little-endian fields preserve every finite IEEE coordinate bit, including signed zero. No structure padding.
	[[nodiscard]] static ESpatialStatus Measure(const FSpatialNavSnapshot& Nav, std::size_t& OutBytes) noexcept;
	[[nodiscard]] static ESpatialStatus Write(const FSpatialNavSnapshot& Nav, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
	// Complete canonical validation without allocation. Failure preserves output; overlapping input/output is rejected.
	[[nodiscard]] static ESpatialStatus Validate(std::span<const std::byte> Bytes) noexcept;
	[[nodiscard]] static ESpatialStatus MeasureCanonical(std::span<const std::byte> Bytes, FSpatialNavSourceCapacity& Out) noexcept;
	// Cold allocation only. Malformed input and allocation failure preserve the original owned lease.
	[[nodiscard]] static ESpatialStatus Load(std::span<const std::byte> Bytes, FSpatialNavLease& Out) noexcept;
	[[nodiscard]] static bool Equal(const FSpatialNavSnapshot& Left, const FSpatialNavSnapshot& Right) noexcept;
	[[nodiscard]] static bool Matches(const FSpatialNavSnapshot& Nav, std::span<const std::byte> Bytes) noexcept;
};
}
