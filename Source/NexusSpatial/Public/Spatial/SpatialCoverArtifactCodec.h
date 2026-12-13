#pragma once

#include "Spatial/SpatialCoverLimits.h"
#include "Spatial/SpatialCoverPoint.h"
#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"
#include <span>

namespace Nexus::Spatial
{
struct FSpatialCoverArtifactView
{
	FSpatialRevision Revision;
	double CellSize = 0.0;
	std::span<const FSpatialCoverPoint> Points;
};

class NEXUSSPATIAL_API FSpatialCoverArtifactCodec
{
public:
	static constexpr std::size_t HeaderBytes = 60;
	static constexpr std::size_t PointBytes = 89;
	static constexpr std::size_t MaxEncodedBytes = HeaderBytes + PointBytes * FSpatialCoverLimits::MaxSamples;

	// All calls validate the complete immutable input without allocating. Failure preserves output.
	[[nodiscard]] static ESpatialStatus Measure(std::span<const std::byte> Bytes, std::size_t& OutPoints) noexcept;
	[[nodiscard]] static ESpatialStatus Validate(std::span<const std::byte> Bytes) noexcept;
	// Success borrows Storage. Bytes must not overlap Storage or Out; overlap is rejected before any write.
	// Failure preserves every Storage element and Out, including previously borrowed views. Unused tails are untouched.
	[[nodiscard]] static ESpatialStatus DecodeInto(std::span<const std::byte> Bytes,
		std::span<FSpatialCoverPoint> Storage, FSpatialCoverArtifactView& Out) noexcept;
};
}
