#pragma once

#include "Spatial/SpatialCoverIndexEntry.h"
#include "Spatial/SpatialCoverArtifactCodec.h"
#include "Spatial/SpatialCoverLimits.h"
#include "Spatial/SpatialCoverPoint.h"
#include "Spatial/SpatialRevision.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>
#include <span>

namespace Nexus::Spatial
{
class FSpatialCoverGenerator;
class FSpatialCoverTile;
using FSpatialCoverLease = RuntimeSupport::TShared<const FSpatialCoverTile>;

class NEXUSSPATIAL_API FSpatialCoverTile
{
	struct FConstructionToken
	{
	private:
		friend class FSpatialCoverGenerator;
		friend class FSpatialCoverPublicationPool;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FSpatialCoverTile(FConstructionToken) noexcept;
	[[nodiscard]] const FSpatialRevision& GetRevision() const noexcept { return Revision; }
	[[nodiscard]] std::span<const FSpatialCoverPoint> GetPoints() const noexcept { return std::span{Points}.first(PointCount); }
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return std::span{Bytes}.first(ByteCount); }
	[[nodiscard]] std::span<const FSpatialCoverIndexEntry> FindCell(const FSpatialPoint& Point) const noexcept;
	[[nodiscard]] std::span<const FSpatialCoverIndexEntry> FindObstacle(std::uint64_t Obstacle) const noexcept;

private:
	friend class FSpatialCoverGenerator;
	friend class FSpatialCoverWork;
	friend class FSpatialCoverPublicationPool;
	static constexpr std::size_t HeaderBytes = FSpatialCoverArtifactCodec::HeaderBytes;
	static constexpr std::size_t PointBytes = FSpatialCoverArtifactCodec::PointBytes;
	void Reset() noexcept;
	[[nodiscard]] bool Seal() noexcept;
	[[nodiscard]] bool Encode() noexcept;
	[[nodiscard]] static bool MakeCellKey(const FSpatialPoint& Point, double Size, std::uint64_t& Out) noexcept;

	FSpatialRevision Revision;
	double CellSize = 0.0;
	std::array<FSpatialCoverPoint, FSpatialCoverLimits::MaxSamples> Points;
	std::array<FSpatialCoverIndexEntry, FSpatialCoverLimits::MaxSamples> Cells;
	std::array<FSpatialCoverIndexEntry, FSpatialCoverLimits::MaxSamples> Obstacles;
	std::array<std::byte, HeaderBytes + PointBytes * FSpatialCoverLimits::MaxSamples> Bytes;
	std::size_t PointCount = 0;
	std::size_t ByteCount = 0;
};
}
