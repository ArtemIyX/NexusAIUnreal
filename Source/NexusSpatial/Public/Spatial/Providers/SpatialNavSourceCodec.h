#pragma once

#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialLimits.h"

namespace Nexus::Spatial
{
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
	// Cold allocation only. Malformed input and allocation failure preserve the original owned lease.
	[[nodiscard]] static ESpatialStatus Load(std::span<const std::byte> Bytes, FSpatialNavLease& Out) noexcept;
	[[nodiscard]] static bool Equal(const FSpatialNavSnapshot& Left, const FSpatialNavSnapshot& Right) noexcept;
	[[nodiscard]] static bool Matches(const FSpatialNavSnapshot& Nav, std::span<const std::byte> Bytes) noexcept;
};
}
