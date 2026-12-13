#pragma once

#include "Spatial/SpatialExposureRaster.h"

namespace Nexus::Spatial
{
// Load's candidate heap excludes caller bytes, previous leases and allocator bookkeeping.
struct FSpatialExposureCapacity
{
	FSpatialRevision Source;
	FSpatialExposureGrid Grid;
	std::uint32_t CellCount = 0;
	std::size_t CanonicalBytes = 0, RetainedBytes = 0, ColdPeakBytes = 0, AllocationCount = 0;
};
class NEXUSSPATIAL_API FSpatialExposureCodec final
{
public:
	static constexpr std::size_t HeaderBytes = 78;
	static constexpr std::size_t CellBytes = 5;
	static constexpr std::size_t MaxEncodedBytes = HeaderBytes + CellBytes * FSpatialExposureRaster::MaxCells;
	// Explicit little-endian fields preserve finite grid IEEE bits. Cells use the raster's normalized values.
	[[nodiscard]] static ESpatialStatus Measure(const FSpatialExposureRaster& Raster, std::size_t& OutBytes) noexcept;
	[[nodiscard]] static ESpatialStatus Write(const FSpatialExposureRaster& Raster, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
	// Full framing and semantic validation without constructing or allocating a raster.
	[[nodiscard]] static ESpatialStatus Validate(std::span<const std::byte> Bytes) noexcept;
	// Failure preserves output; overlapping input/output is rejected.
	[[nodiscard]] static ESpatialStatus MeasureCanonical(std::span<const std::byte> Bytes, FSpatialExposureCapacity& Out) noexcept;
	// Cold allocation only. Rejects noncanonical cells and preserves the owned output on every failure.
	[[nodiscard]] static ESpatialStatus Load(std::span<const std::byte> Bytes, FSpatialExposureLease& Out) noexcept;
	[[nodiscard]] static bool Equal(const FSpatialExposureRaster& Left, const FSpatialExposureRaster& Right) noexcept;
	[[nodiscard]] static bool Matches(const FSpatialExposureRaster& Raster, std::span<const std::byte> Bytes) noexcept;
};
}
