#include "Spatial/SpatialCoverTile.h"
#include "SpatialTrace.h"
#include <bit>
#include <concepts>

namespace Nexus::Spatial
{
class FSpatialCoverWriter
{
public:
	explicit FSpatialCoverWriter(std::span<std::byte> InBytes) noexcept : Bytes(InBytes) {}

	template <std::unsigned_integral T> void Write(T Value) noexcept
	{
		if (sizeof(T) > Bytes.size() - Offset)
		{
			bIsValid = false;
			return;
		}
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Bytes[Offset++] = static_cast<std::byte>((static_cast<std::uint64_t>(Value) >> (8 * Index)) & 0xFF);
		}
	}

	void WriteDouble(double Value) noexcept
	{
		Write(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
	}

	void WritePoint(const FSpatialPoint& Point) noexcept
	{
		WriteDouble(Point.X);
		WriteDouble(Point.Y);
		WriteDouble(Point.Z);
	}

	void WriteCover(const FSpatialCoverPoint& Point) noexcept
	{
		Write(Point.Key.Edge);
		Write(Point.Key.Sample);
		Write(Point.Location.Polygon);
		WritePoint(Point.Location.Position);
		WritePoint(Point.WalkableNormal);
		Write(Point.Obstacle);
		Write(Point.Material);
		Write(Point.CoveredDirections);
		Write(Point.Peeks);
		Write(Point.Protection);
		Write(static_cast<std::uint8_t>(Point.Height));
	}

	[[nodiscard]] bool IsValid(std::size_t Expected) const noexcept { return bIsValid && Offset == Expected; }

private:
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	bool bIsValid = true;
};

bool FSpatialCoverTile::Encode() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverEncoding);
	constexpr std::uint32_t Magic = 0x564F434E; // NCOV
	constexpr std::uint32_t Version = 1;
	FSpatialCoverWriter Writer(Bytes);
	Writer.Write(Magic);
	Writer.Write(Version);
	Writer.Write(Revision.Key.World);
	Writer.Write(Revision.Key.Tile);
	Writer.Write(Revision.Tile);
	Writer.Write(Revision.Navigation);
	Writer.Write(Revision.Collision);
	Writer.WriteDouble(CellSize);
	Writer.Write(static_cast<std::uint32_t>(PointCount));
	for (const FSpatialCoverPoint& Point : GetPoints())
	{
		Writer.WriteCover(Point);
	}
	const std::size_t Expected = HeaderBytes + PointBytes * PointCount;
	if (!Writer.IsValid(Expected))
	{
		return false;
	}
	ByteCount = Expected;
	return true;
}
}
