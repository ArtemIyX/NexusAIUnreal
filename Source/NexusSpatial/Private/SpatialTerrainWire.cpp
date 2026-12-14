#include "Spatial/SpatialTerrainTile.h"
#include "SpatialTrace.h"
#include <bit>
#include <type_traits>

namespace Nexus::Spatial
{
class FSpatialTerrainWire
{
public:
	explicit FSpatialTerrainWire(std::span<std::byte> InBytes) noexcept : Bytes(InBytes) {}

	template <typename T> void Write(T Value) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			const std::byte Byte{static_cast<std::uint8_t>(Value >> (8 * Index))};
			Bytes[Cursor++] = Byte;
			Hash ^= std::to_integer<std::uint8_t>(Byte);
			Hash *= Prime;
		}
	}

	void WriteDouble(double Value) noexcept;
	void WriteCell(const FSpatialTerrainCell& Cell) noexcept;
	[[nodiscard]] std::uint64_t GetId() const noexcept { return Hash == 0 ? 1 : Hash; }

private:
	static constexpr std::uint64_t Prime = 1099511628211ULL;
	std::span<std::byte> Bytes;
	std::size_t Cursor = 0;
	std::uint64_t Hash = 14695981039346656037ULL;
};

void FSpatialTerrainWire::WriteDouble(double Value) noexcept
{
	Write(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
}

void FSpatialTerrainWire::WriteCell(const FSpatialTerrainCell& Cell) noexcept
{
	constexpr std::uint8_t HasHeight = 1u << 0;
	constexpr std::uint8_t HasSlope = 1u << 1;
	WriteDouble(Cell.Height);
	Write(Cell.HorizonSampled);
	Write(Cell.HorizonComplete);
	Write(Cell.CrestFacing);
	Write(Cell.MilitaryCrestFacing);
	for (std::int8_t Degrees : Cell.HorizonDegrees)
	{
		Write(static_cast<std::uint8_t>(Degrees));
	}
	Write(Cell.SlopeDegrees);
	Write(static_cast<std::uint8_t>((Cell.bHasHeight ? HasHeight : 0) | (Cell.bHasSlope ? HasSlope : 0)));
}

void FSpatialTerrainTile::Encode() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_TerrainEncoding);
	constexpr std::uint32_t Magic = 0x5254534e;
	constexpr std::uint16_t Version = 1;
	FSpatialTerrainWire Writer({Bytes.data(), Bytes.size()});
	Writer.Write(Magic);
	Writer.Write(Version);
	Writer.Write(Source.Key.World);
	Writer.Write(Source.Key.Tile);
	Writer.Write(Source.Tile);
	Writer.Write(Source.Navigation);
	Writer.Write(Source.Collision);
	Writer.Write(Grid.Width);
	Writer.Write(Grid.Height);
	Writer.WriteDouble(Grid.OriginX);
	Writer.WriteDouble(Grid.OriginY);
	Writer.WriteDouble(Grid.CellSize);
	Writer.WriteDouble(Grid.HorizonRange);
	for (const FSpatialTerrainCell& Cell : Cells)
	{
		Writer.WriteCell(Cell);
	}
	ContentId = Writer.GetId();
}
}
