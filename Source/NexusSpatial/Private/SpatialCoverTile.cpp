#include "Spatial/SpatialCoverTile.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Spatial
{
class FSpatialCoverIndexOrder
{
public:
	[[nodiscard]] static bool SortsBefore(const FSpatialCoverIndexEntry& Left, const FSpatialCoverIndexEntry& Right) noexcept
	{
		return Left.Key < Right.Key || (Left.Key == Right.Key && Left.Point < Right.Point);
	}

	[[nodiscard]] static bool KeyBefore(const FSpatialCoverIndexEntry& Entry, std::uint64_t Key) noexcept
	{
		return Entry.Key < Key;
	}

	[[nodiscard]] static bool KeyAfter(std::uint64_t Key, const FSpatialCoverIndexEntry& Entry) noexcept
	{
		return Key < Entry.Key;
	}

	[[nodiscard]] static std::span<const FSpatialCoverIndexEntry> Find(
		std::span<const FSpatialCoverIndexEntry> Index, std::uint64_t Key) noexcept
	{
		const std::span<const FSpatialCoverIndexEntry>::iterator First = std::lower_bound(Index.begin(), Index.end(), Key, &KeyBefore);
		const std::span<const FSpatialCoverIndexEntry>::iterator End = std::upper_bound(First, Index.end(), Key, &KeyAfter);
		return {First, End};
	}
};

FSpatialCoverTile::FSpatialCoverTile(FConstructionToken) noexcept
{
}

void FSpatialCoverTile::Reset() noexcept
{
	Revision = {};
	CellSize = 0.0;
	Points = {};
	Cells = {};
	Obstacles = {};
	Bytes = {};
	PointCount = 0;
	ByteCount = 0;
}

bool FSpatialCoverTile::MakeCellKey(const FSpatialPoint& Point, double Size, std::uint64_t& Out) noexcept
{
	const double X = std::floor(Point.X / Size);
	const double Y = std::floor(Point.Y / Size);
	constexpr double Min = std::numeric_limits<std::int32_t>::min();
	constexpr double Max = std::numeric_limits<std::int32_t>::max();
	if (!(X >= Min && X <= Max && Y >= Min && Y <= Max))
	{
		return false;
	}
	const std::uint32_t KeyX = static_cast<std::uint32_t>(static_cast<std::int32_t>(X));
	const std::uint32_t KeyY = static_cast<std::uint32_t>(static_cast<std::int32_t>(Y));
	Out = (static_cast<std::uint64_t>(KeyX) << 32) | KeyY;
	return true;
}

bool FSpatialCoverTile::Seal() noexcept
{
	{
		NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverIndex);
		for (std::size_t Index = 0; Index < PointCount; ++Index)
		{
			const FSpatialCoverPoint& Point = Points[Index];
			std::uint64_t Key = 0;
			if (!MakeCellKey(Point.Location.Position, CellSize, Key))
			{
				return false;
			}
			const std::uint16_t Row = static_cast<std::uint16_t>(Index);
			Cells[Index] = {Key, Row};
			Obstacles[Index] = {Point.Obstacle, Row};
		}
		std::sort(Cells.begin(), Cells.begin() + PointCount, &FSpatialCoverIndexOrder::SortsBefore);
		std::sort(Obstacles.begin(), Obstacles.begin() + PointCount, &FSpatialCoverIndexOrder::SortsBefore);
	}
	return Encode();
}

std::span<const FSpatialCoverIndexEntry> FSpatialCoverTile::FindCell(const FSpatialPoint& Point) const noexcept
{
	std::uint64_t Key = 0;
	return MakeCellKey(Point, CellSize, Key) ? FSpatialCoverIndexOrder::Find(std::span{Cells}.first(PointCount), Key)
		: std::span<const FSpatialCoverIndexEntry>{};
}

std::span<const FSpatialCoverIndexEntry> FSpatialCoverTile::FindObstacle(std::uint64_t Obstacle) const noexcept
{
	return FSpatialCoverIndexOrder::Find(std::span{Obstacles}.first(PointCount), Obstacle);
}
}
