#include "Spatial/SpatialTerrainTile.h"
#include "Spatial/SpatialTerrainArtifactCodec.h"
#include "SpatialTerrainArtifactGridValidation.h"
#include "SpatialGridAxis.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <bit>
#include <concepts>
#include <limits>

namespace Nexus::Spatial
{
namespace
{
constexpr std::uint32_t SpatialTerrainArtifactMagic = 0x5254534e;
constexpr std::uint16_t SpatialTerrainArtifactVersion = 1;
constexpr std::uint8_t SpatialTerrainArtifactHasHeight = 1u << 0;
constexpr std::uint8_t SpatialTerrainArtifactHasSlope = 1u << 1;
void HashSpatialTerrainArtifactByte(std::uint64_t& Hash, std::uint8_t Byte) noexcept
{
	Hash ^= Byte;
	Hash *= 1099511628211ULL;
}
template <typename Archive, typename Revision, typename Grid>
void WalkSpatialTerrainArtifactHeader(Archive& Wire, Revision& Source, Grid& Description) noexcept
{
	Wire.Match(SpatialTerrainArtifactMagic, ESpatialStatus::InvalidInput);
	Wire.Match(SpatialTerrainArtifactVersion, ESpatialStatus::UnsupportedVersion);
	Wire.Unsigned(Source.Key.World); Wire.Unsigned(Source.Key.Tile); Wire.Unsigned(Source.Tile);
	Wire.Unsigned(Source.Navigation); Wire.Unsigned(Source.Collision);
	Wire.Unsigned(Description.Width); Wire.Unsigned(Description.Height);
	Wire.Real(Description.OriginX); Wire.Real(Description.OriginY); Wire.Real(Description.CellSize); Wire.Real(Description.HorizonRange);
}
template <typename Archive, typename Cell> void WalkSpatialTerrainArtifactCell(Archive& Wire, Cell& Value) noexcept
{
	Wire.Real(Value.Height);
	Wire.Unsigned(Value.HorizonSampled); Wire.Unsigned(Value.HorizonComplete);
	Wire.Unsigned(Value.CrestFacing); Wire.Unsigned(Value.MilitaryCrestFacing);
	for (auto& Degrees : Value.HorizonDegrees) { Wire.Angle(Degrees); }
	Wire.Unsigned(Value.SlopeDegrees); Wire.Flags(Value);
}
class FSpatialTerrainArtifactWriter
{
public:
	explicit FSpatialTerrainArtifactWriter(std::span<std::byte> InBytes) noexcept : Bytes(InBytes) {}
	template <std::unsigned_integral T> void Unsigned(T Value) noexcept
	{
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			const auto Byte = static_cast<std::uint8_t>(Value >> (8 * Index));
			Bytes[Cursor++] = static_cast<std::byte>(Byte);
			HashSpatialTerrainArtifactByte(Hash, Byte);
		}
	}
	template <std::unsigned_integral T> void Match(T Value, ESpatialStatus) noexcept { Unsigned(Value); }
	void Real(double Value) noexcept { Unsigned(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value)); }
	void Angle(std::int8_t Value) noexcept { Unsigned(static_cast<std::uint8_t>(Value)); }
	void Flags(const FSpatialTerrainCell& Value) noexcept
	{
		Unsigned(static_cast<std::uint8_t>((Value.bHasHeight ? SpatialTerrainArtifactHasHeight : 0)
			| (Value.bHasSlope ? SpatialTerrainArtifactHasSlope : 0)));
	}
	[[nodiscard]] std::uint64_t GetId() const noexcept { return Hash == 0 ? 1 : Hash; }
private:
	std::span<std::byte> Bytes;
	std::size_t Cursor = 0;
	std::uint64_t Hash = 14695981039346656037ULL;
};
class FSpatialTerrainArtifactReader
{
public:
	explicit FSpatialTerrainArtifactReader(std::span<const std::byte> InBytes) noexcept : Bytes(InBytes) {}
	template <std::unsigned_integral T> void Unsigned(T& Value) noexcept
	{
		if (Cursor > Bytes.size() || sizeof(T) > Bytes.size() - Cursor)
		{
			Status = ESpatialStatus::InvalidInput;
			return;
		}
		std::uint64_t Read = 0;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			const auto Byte = std::to_integer<std::uint8_t>(Bytes[Cursor++]);
			Read |= static_cast<std::uint64_t>(Byte) << (8 * Index);
			HashSpatialTerrainArtifactByte(Hash, Byte);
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
	void Angle(std::int8_t& Value) noexcept
	{
		std::uint8_t Bits = 0;
		Unsigned(Bits);
		Value = std::bit_cast<std::int8_t>(Bits);
	}
	void Flags(FSpatialTerrainCell& Value) noexcept
	{
		std::uint8_t Bits = 0;
		Unsigned(Bits);
		if ((Bits & ~(SpatialTerrainArtifactHasHeight | SpatialTerrainArtifactHasSlope)) != 0) { Status = ESpatialStatus::InvalidInput; }
		Value.bHasHeight = (Bits & SpatialTerrainArtifactHasHeight) != 0;
		Value.bHasSlope = (Bits & SpatialTerrainArtifactHasSlope) != 0;
	}
	[[nodiscard]] ESpatialStatus GetStatus() const noexcept { return Status; }
	[[nodiscard]] std::uint64_t GetId() const noexcept { return Hash == 0 ? 1 : Hash; }
	[[nodiscard]] bool Done() const noexcept { return Status == ESpatialStatus::Ready && Cursor == Bytes.size(); }
private:
	std::span<const std::byte> Bytes;
	std::size_t Cursor = 0;
	std::uint64_t Hash = 14695981039346656037ULL;
	ESpatialStatus Status = ESpatialStatus::Ready;
};
bool SpatialTerrainArtifactOverlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty()) { return false; }
	const auto First = reinterpret_cast<std::uintptr_t>(A.data());
	const auto Second = reinterpret_cast<std::uintptr_t>(B.data());
	return First <= Second ? Second - First < A.size() : First - Second < B.size();
}
bool IsSpatialTerrainArtifactCellValid(const FSpatialTerrainCell& Cell) noexcept
{
	if (std::abs(Cell.Height) > FSpatialTerrainLimits::MaxHeight || Cell.SlopeDegrees > 90
		|| (!Cell.bHasSlope && Cell.SlopeDegrees != 0) || (Cell.HorizonComplete & ~Cell.HorizonSampled) != 0)
	{
		return false;
	}
	if (!Cell.bHasHeight && (Cell.Height != 0.0 || Cell.bHasSlope || Cell.HorizonSampled != 0
		|| Cell.HorizonComplete != 0 || Cell.CrestFacing != 0 || Cell.MilitaryCrestFacing != 0))
	{
		return false;
	}
	for (std::size_t Direction = 0; Direction < Cell.HorizonDegrees.size(); ++Direction)
	{
		const auto Degrees = Cell.HorizonDegrees[Direction];
		if (Degrees < -90 || Degrees > 90 || ((Cell.HorizonSampled & (1u << Direction)) == 0 && Degrees != 0))
		{
			return false;
		}
	}
	return true;
}
ESpatialStatus ReadSpatialTerrainArtifact(std::span<const std::byte> Bytes,
	FSpatialTerrainArtifactView& View, std::size_t& Count) noexcept
{
	if (Bytes.size() < FSpatialTerrainArtifactCodec::HeaderBytes) { return ESpatialStatus::InvalidInput; }
	if (Bytes.size() > FSpatialTerrainArtifactCodec::MaxEncodedBytes) { return ESpatialStatus::Capacity; }
	FSpatialTerrainArtifactReader Reader(Bytes);
	WalkSpatialTerrainArtifactHeader(Reader, View.Source, View.Grid);
	if (Reader.GetStatus() != ESpatialStatus::Ready) { return Reader.GetStatus(); }
	if (!View.Source.IsValid() || !IsSpatialTerrainArtifactGridValid(View.Grid)) { return ESpatialStatus::InvalidInput; }
	Count = static_cast<std::size_t>(View.Grid.Width) * View.Grid.Height;
	if (View.Grid.Width > FSpatialTerrainLimits::MaxAxis || View.Grid.Height > FSpatialTerrainLimits::MaxAxis
		|| Count > FSpatialTerrainLimits::MaxCells) { return ESpatialStatus::Capacity; }
	if (Bytes.size() != FSpatialTerrainArtifactCodec::HeaderBytes + Count * FSpatialTerrainArtifactCodec::CellBytes)
	{
		return ESpatialStatus::InvalidInput;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		FSpatialTerrainCell Cell;
		WalkSpatialTerrainArtifactCell(Reader, Cell);
		if (Reader.GetStatus() != ESpatialStatus::Ready || !IsSpatialTerrainArtifactCellValid(Cell)) { return ESpatialStatus::InvalidInput; }
	}
	View.ContentId = Reader.GetId();
	return Reader.Done() ? ESpatialStatus::Ready : ESpatialStatus::InvalidInput;
}
}

void FSpatialTerrainTile::Encode() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_TerrainEncoding);
	FSpatialTerrainArtifactWriter Writer({Bytes.data(), Bytes.size()});
	WalkSpatialTerrainArtifactHeader(Writer, Source, Grid);
	for (const FSpatialTerrainCell& Cell : Cells) { WalkSpatialTerrainArtifactCell(Writer, Cell); }
	ContentId = Writer.GetId();
}
ESpatialStatus FSpatialTerrainArtifactCodec::Measure(std::span<const std::byte> Bytes, std::size_t& OutCells) noexcept
{
	FSpatialTerrainArtifactView View;
	std::size_t Count = 0;
	const auto Status = ReadSpatialTerrainArtifact(Bytes, View, Count);
	if (Status == ESpatialStatus::Ready) { OutCells = Count; }
	return Status;
}
ESpatialStatus FSpatialTerrainArtifactCodec::Validate(std::span<const std::byte> Bytes) noexcept
{
	std::size_t Count = 0;
	return Measure(Bytes, Count);
}
ESpatialStatus FSpatialTerrainArtifactCodec::DecodeInto(std::span<const std::byte> Bytes,
	std::span<FSpatialTerrainCell> Storage, FSpatialTerrainArtifactView& Out) noexcept
{
	FSpatialTerrainArtifactView Candidate;
	std::size_t Count = 0;
	const auto Status = ReadSpatialTerrainArtifact(Bytes, Candidate, Count);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Storage.size() < Count) { return ESpatialStatus::Capacity; }
	if (Storage.size() > std::numeric_limits<std::size_t>::max() / sizeof(FSpatialTerrainCell)
		|| SpatialTerrainArtifactOverlap(Bytes, std::as_bytes(Storage))
		|| SpatialTerrainArtifactOverlap(Bytes, std::as_bytes(std::span{&Out, 1})))
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialTerrainArtifactReader Reader(Bytes);
	WalkSpatialTerrainArtifactHeader(Reader, Candidate.Source, Candidate.Grid);
	for (std::size_t Index = 0; Index < Count; ++Index) { WalkSpatialTerrainArtifactCell(Reader, Storage[Index]); }
	Candidate.Cells = Storage.first(Count);
	Out = Candidate;
	return ESpatialStatus::Ready;
}
const FSpatialTerrainCell* FSpatialTerrainArtifactView::FindCell(double X, double Y) const noexcept
{
	const std::size_t Count = static_cast<std::size_t>(Grid.Width) * Grid.Height;
	if (!Source.IsValid() || !IsSpatialTerrainArtifactGridValid(Grid) || Grid.Width > FSpatialTerrainLimits::MaxAxis
		|| Grid.Height > FSpatialTerrainLimits::MaxAxis || Count > FSpatialTerrainLimits::MaxCells || Cells.size() != Count)
	{
		return nullptr;
	}
	const std::size_t Column = FSpatialGridAxis{Grid.OriginX, Grid.CellSize, Grid.Width}.Find(X);
	const std::size_t Row = FSpatialGridAxis{Grid.OriginY, Grid.CellSize, Grid.Height}.Find(Y);
	return Column < Grid.Width && Row < Grid.Height ? &Cells[Row * Grid.Width + Column] : nullptr;
}
}
