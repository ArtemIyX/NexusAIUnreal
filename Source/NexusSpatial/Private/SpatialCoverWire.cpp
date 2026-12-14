#include "Spatial/SpatialCoverTile.h"
#include "Spatial/SpatialCoverArtifactCodec.h"
#include "Spatial/SpatialCoverPeek.h"
#include "SpatialTrace.h"
#include "SpatialCoverArtifactCellKey.h"
#include <bit>
#include <cmath>
#include <concepts>
#include <limits>

namespace Nexus::Spatial
{
namespace
{
constexpr std::uint32_t SpatialCoverArtifactMagic = 0x564F434E;
constexpr std::uint32_t SpatialCoverArtifactVersion = 1;

// These walkers are shared by the existing writer and both read passes.
template <typename Archive, typename Point> void WalkSpatialCoverArtifactPosition(Archive& Wire, Point& Value) noexcept
{
	Wire.Real(Value.X); Wire.Real(Value.Y); Wire.Real(Value.Z);
}
template <typename Archive, typename Point> void WalkSpatialCoverArtifactRecord(Archive& Wire, Point& Value) noexcept
{
	Wire.Unsigned(Value.Key.Edge); Wire.Unsigned(Value.Key.Sample); Wire.Unsigned(Value.Location.Polygon);
	WalkSpatialCoverArtifactPosition(Wire, Value.Location.Position);
	WalkSpatialCoverArtifactPosition(Wire, Value.WalkableNormal);
	Wire.Unsigned(Value.Obstacle); Wire.Unsigned(Value.Material); Wire.Unsigned(Value.CoveredDirections);
	Wire.Unsigned(Value.Peeks); Wire.Unsigned(Value.Protection); Wire.CoverHeight(Value.Height);
}
template <typename Archive, typename Revision, typename Size, typename Count>
void WalkSpatialCoverArtifactHeader(Archive& Wire, Revision& Source, Size& CellSize, Count& Points) noexcept
{
	Wire.Match(SpatialCoverArtifactMagic, ESpatialStatus::InvalidInput);
	Wire.Match(SpatialCoverArtifactVersion, ESpatialStatus::UnsupportedVersion);
	Wire.Unsigned(Source.Key.World); Wire.Unsigned(Source.Key.Tile); Wire.Unsigned(Source.Tile);
	Wire.Unsigned(Source.Navigation); Wire.Unsigned(Source.Collision); Wire.Real(CellSize); Wire.Unsigned(Points);
}
class FSpatialCoverArtifactWriter
{
public:
	explicit FSpatialCoverArtifactWriter(std::span<std::byte> InBytes) noexcept : Bytes(InBytes) {}
	template <std::unsigned_integral T> void Unsigned(T Value) noexcept
	{
		if (Offset > Bytes.size() || sizeof(T) > Bytes.size() - Offset)
		{
			bValid = false;
			return;
		}
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Bytes[Offset++] = static_cast<std::byte>((static_cast<std::uint64_t>(Value) >> (8 * Index)) & 0xFF);
		}
	}
	template <std::unsigned_integral T> void Match(T Value, ESpatialStatus) noexcept { Unsigned(Value); }
	void Real(double Value) noexcept { Unsigned(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value)); }
	void CoverHeight(ESpatialCoverHeight Value) noexcept { Unsigned(static_cast<std::uint8_t>(Value)); }
	[[nodiscard]] bool IsValid(std::size_t Expected) const noexcept { return bValid && Offset == Expected; }
private:
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	bool bValid = true;
};
class FSpatialCoverArtifactReader
{
public:
	explicit FSpatialCoverArtifactReader(std::span<const std::byte> InBytes) noexcept : Bytes(InBytes) {}
	template <std::unsigned_integral T> void Unsigned(T& Value) noexcept
	{
		if (Offset > Bytes.size() || sizeof(T) > Bytes.size() - Offset)
		{
			Status = ESpatialStatus::InvalidInput;
			return;
		}
		std::uint64_t Read = 0;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Read |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(Bytes[Offset++])) << (8 * Index);
		}
		Value = static_cast<T>(Read);
	}
	template <std::unsigned_integral T> void Match(T Expected, ESpatialStatus Failure) noexcept
	{
		T Value = 0;
		Unsigned(Value);
		if (Value != Expected && Status == ESpatialStatus::Ready) { Status = Failure; }
	}
	void Real(double& Value) noexcept
	{
		std::uint64_t Bits = 0;
		Unsigned(Bits);
		Value = std::bit_cast<double>(Bits);
		if (!std::isfinite(Value) || (Value == 0.0 && std::signbit(Value))) { Status = ESpatialStatus::InvalidInput; }
	}
	void CoverHeight(ESpatialCoverHeight& Value) noexcept
	{
		std::uint8_t Read = 0;
		Unsigned(Read);
		Value = static_cast<ESpatialCoverHeight>(Read);
	}
	[[nodiscard]] ESpatialStatus GetStatus() const noexcept { return Status; }
	[[nodiscard]] bool Done() const noexcept { return Status == ESpatialStatus::Ready && Offset == Bytes.size(); }
private:
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	ESpatialStatus Status = ESpatialStatus::Ready;
};
bool SpatialCoverArtifactOverlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty()) { return false; }
	const auto First = reinterpret_cast<std::uintptr_t>(A.data());
	const auto Second = reinterpret_cast<std::uintptr_t>(B.data());
	return First <= Second ? Second - First < A.size() : First - Second < B.size();
}
ESpatialStatus ReadSpatialCoverArtifact(std::span<const std::byte> Bytes,
	FSpatialCoverArtifactView& View, std::uint32_t& Count) noexcept
{
	if (Bytes.size() < FSpatialCoverArtifactCodec::HeaderBytes) { return ESpatialStatus::InvalidInput; }
	if (Bytes.size() > FSpatialCoverArtifactCodec::MaxEncodedBytes) { return ESpatialStatus::Capacity; }
	FSpatialCoverArtifactReader Reader(Bytes);
	WalkSpatialCoverArtifactHeader(Reader, View.Revision, View.CellSize, Count);
	if (Reader.GetStatus() != ESpatialStatus::Ready) { return Reader.GetStatus(); }
	if (!View.Revision.IsValid() || View.CellSize <= 0.0) { return ESpatialStatus::InvalidInput; }
	if (Count > FSpatialCoverLimits::MaxSamples) { return ESpatialStatus::Capacity; }
	if (Bytes.size() != FSpatialCoverArtifactCodec::HeaderBytes + Count * FSpatialCoverArtifactCodec::PointBytes)
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialCoverKey Previous;
	constexpr std::uint8_t Peeks = static_cast<std::uint8_t>(ESpatialCoverPeek::Left)
		| static_cast<std::uint8_t>(ESpatialCoverPeek::Right) | static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		FSpatialCoverPoint Point;
		WalkSpatialCoverArtifactRecord(Reader, Point);
		std::uint64_t CellKey = 0;
		if (!TryMakeSpatialCoverArtifactCellKey(Point.Location.Position, View.CellSize, CellKey)
			|| Reader.GetStatus() != ESpatialStatus::Ready || Point.Key.Edge == 0 || Point.Location.Polygon == 0
			|| Point.Obstacle == 0 || Point.CoveredDirections == 0 || (Point.Peeks & ~Peeks) != 0
			|| Point.Height > ESpatialCoverHeight::Standing || Point.WalkableNormal.Z != 0.0
			|| (Point.WalkableNormal.X == 0.0 && Point.WalkableNormal.Y == 0.0)
			|| (Point.Height == ESpatialCoverHeight::Standing
				&& (Point.Peeks & static_cast<std::uint8_t>(ESpatialCoverPeek::Over)) != 0)
			|| (Index != 0 && (Point.Key.Edge < Previous.Edge
				|| (Point.Key.Edge == Previous.Edge && Point.Key.Sample <= Previous.Sample))))
		{
			return ESpatialStatus::InvalidInput;
		}
		Previous = Point.Key;
	}
	return Reader.Done() ? ESpatialStatus::Ready : ESpatialStatus::InvalidInput;
}
}

bool FSpatialCoverTile::Encode() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverEncoding);
	FSpatialCoverArtifactWriter Writer(Bytes);
	const std::uint32_t Count = static_cast<std::uint32_t>(PointCount);
	WalkSpatialCoverArtifactHeader(Writer, Revision, CellSize, Count);
	for (const FSpatialCoverPoint& Point : GetPoints())
	{
		WalkSpatialCoverArtifactRecord(Writer, Point);
	}
	const std::size_t Expected = HeaderBytes + PointBytes * PointCount;
	if (!Writer.IsValid(Expected)) { return false; }
	ByteCount = Expected;
	return true;
}
ESpatialStatus FSpatialCoverArtifactCodec::Measure(std::span<const std::byte> Bytes, std::size_t& OutPoints) noexcept
{
	FSpatialCoverArtifactView View;
	std::uint32_t Count = 0;
	const auto Status = ReadSpatialCoverArtifact(Bytes, View, Count);
	if (Status == ESpatialStatus::Ready) { OutPoints = Count; }
	return Status;
}
ESpatialStatus FSpatialCoverArtifactCodec::Validate(std::span<const std::byte> Bytes) noexcept
{
	std::size_t Count = 0;
	return Measure(Bytes, Count);
}
ESpatialStatus FSpatialCoverArtifactCodec::DecodeInto(std::span<const std::byte> Bytes,
	std::span<FSpatialCoverPoint> Storage, FSpatialCoverArtifactView& Out) noexcept
{
	FSpatialCoverArtifactView Candidate;
	std::uint32_t Count = 0;
	const auto Status = ReadSpatialCoverArtifact(Bytes, Candidate, Count);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Storage.size() < Count) { return ESpatialStatus::Capacity; }
	if (Storage.size() > std::numeric_limits<std::size_t>::max() / sizeof(FSpatialCoverPoint)
		|| SpatialCoverArtifactOverlap(Bytes, std::as_bytes(Storage))
		|| SpatialCoverArtifactOverlap(Bytes, std::as_bytes(std::span{&Out, 1})))
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialCoverArtifactReader Reader(Bytes);
	WalkSpatialCoverArtifactHeader(Reader, Candidate.Revision, Candidate.CellSize, Count);
	for (std::size_t Index = 0; Index < Count; ++Index) { WalkSpatialCoverArtifactRecord(Reader, Storage[Index]); }
	Candidate.Points = Storage.first(Count);
	Out = Candidate;
	return ESpatialStatus::Ready;
}
}
