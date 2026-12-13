#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/Providers/SpatialProviderRevision.h"

#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::Spatial
{
namespace
{
constexpr std::uint32_t ExposureCodecMagic = 0x4553584E;
constexpr std::uint16_t ExposureCodecVersion = 1;
constexpr double ExposureCodecMinCellSize = 0.125;
constexpr double ExposureCodecMaxCellSize = 64.0;
constexpr std::size_t ExposureCodecRevisionOffset = 6;
static_assert(sizeof(double) == 8 && sizeof(float) == 4 && std::numeric_limits<double>::is_iec559 && std::numeric_limits<float>::is_iec559);
struct FExposureCodecWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	void Put(std::uint64_t Value, std::size_t Count) noexcept
	{
		for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset++] = static_cast<std::byte>((Value >> (8 * Index)) & 255); }
	}
};
struct FExposureCodecReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	std::uint64_t Get(std::size_t Count) noexcept
	{
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < Count; ++Index) { Value |= static_cast<std::uint64_t>(Bytes[Offset++]) << (8 * Index); }
		return Value;
	}
	FSpatialExposureGrid Grid() noexcept
	{
		FSpatialExposureGrid Result;
		Result.OriginX = std::bit_cast<double>(Get(8));
		Result.OriginY = std::bit_cast<double>(Get(8));
		Result.CellSize = std::bit_cast<double>(Get(8));
		Result.Width = static_cast<std::uint16_t>(Get(2));
		Result.Height = static_cast<std::uint16_t>(Get(2));
		return Result;
	}
};
ESpatialStatus ExposureCodecValidateGrid(const FSpatialExposureGrid& Grid, std::size_t Count) noexcept
{
	if (!std::isfinite(Grid.OriginX) || !std::isfinite(Grid.OriginY) || !std::isfinite(Grid.CellSize)
		|| Grid.Width == 0 || Grid.Height == 0 || Grid.CellSize < ExposureCodecMinCellSize || Grid.CellSize > ExposureCodecMaxCellSize
		|| Grid.OriginX < -FSpatialExposureRaster::MaxCoordinate || Grid.OriginY < -FSpatialExposureRaster::MaxCoordinate
		|| Grid.OriginX + Grid.Width * Grid.CellSize > FSpatialExposureRaster::MaxCoordinate
		|| Grid.OriginY + Grid.Height * Grid.CellSize > FSpatialExposureRaster::MaxCoordinate)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Grid.Width > FSpatialExposureRaster::MaxAxis || Grid.Height > FSpatialExposureRaster::MaxAxis
		|| Count > FSpatialExposureRaster::MaxCells
		|| Count > (FSpatialExposureRaster::MaxBytes - sizeof(FSpatialExposureRaster)) / sizeof(FSpatialExposureCell))
	{
		return ESpatialStatus::Capacity;
	}
	return Count == static_cast<std::size_t>(Grid.Width) * Grid.Height ? ESpatialStatus::Ready : ESpatialStatus::InvalidInput;
}
bool ExposureCodecValidCell(std::uint32_t Bits, std::uint8_t Present) noexcept
{
	const auto Value = std::bit_cast<float>(Bits);
	return Present <= 1 && std::isfinite(Value) && Value >= 0.0F && Value <= 1.0F
		&& ((Present != 0 && Value != 0.0F) || Bits == 0);
}
bool ExposureCodecSameGrid(const FSpatialExposureGrid& Left, const FSpatialExposureGrid& Right) noexcept
{
	return std::bit_cast<std::uint64_t>(Left.OriginX) == std::bit_cast<std::uint64_t>(Right.OriginX)
		&& std::bit_cast<std::uint64_t>(Left.OriginY) == std::bit_cast<std::uint64_t>(Right.OriginY)
		&& std::bit_cast<std::uint64_t>(Left.CellSize) == std::bit_cast<std::uint64_t>(Right.CellSize)
		&& Left.Width == Right.Width && Left.Height == Right.Height;
}
ESpatialStatus ExposureCodecValidateBytes(std::span<const std::byte> Bytes, FSpatialRevision& Revision, FSpatialExposureGrid& Grid, std::uint32_t& Count) noexcept
{
	if (Bytes.size() < FSpatialExposureCodec::HeaderBytes) { return ESpatialStatus::InvalidInput; }
	FExposureCodecReader Reader{Bytes};
	if (Reader.Get(4) != ExposureCodecMagic) { return ESpatialStatus::InvalidInput; }
	if (Reader.Get(2) != ExposureCodecVersion) { return ESpatialStatus::UnsupportedVersion; }
	if (FSpatialProviderRevisionCodec::Decode(Bytes.subspan(ExposureCodecRevisionOffset, FSpatialProviderRevisionCodec::EncodedBytes), Revision) != ESpatialStatus::Ready)
	{
		return ESpatialStatus::InvalidInput;
	}
	Reader.Offset += FSpatialProviderRevisionCodec::EncodedBytes;
	Grid = Reader.Grid();
	Count = static_cast<std::uint32_t>(Reader.Get(4));
	const auto Status = ExposureCodecValidateGrid(Grid, Count);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Bytes.size() != FSpatialExposureCodec::HeaderBytes + Count * FSpatialExposureCodec::CellBytes) { return ESpatialStatus::InvalidInput; }
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto Bits = static_cast<std::uint32_t>(Reader.Get(4));
		const auto Present = static_cast<std::uint8_t>(Reader.Get(1));
		if (!ExposureCodecValidCell(Bits, Present)) { return ESpatialStatus::InvalidInput; }
	}
	return ESpatialStatus::Ready;
}
}
ESpatialStatus FSpatialExposureCodec::Measure(const FSpatialExposureRaster& Raster, std::size_t& OutBytes) noexcept
{
	if (!Raster.GetSource().IsValid()) { return ESpatialStatus::InvalidInput; }
	const auto Cells = Raster.GetCells();
	const auto Status = ExposureCodecValidateGrid(Raster.GetGrid(), Cells.size());
	if (Status != ESpatialStatus::Ready) { return Status; }
	for (const auto& Cell : Cells)
	{
		if (!ExposureCodecValidCell(std::bit_cast<std::uint32_t>(Cell.Exposure), static_cast<std::uint8_t>(Cell.bHasExposure))) { return ESpatialStatus::InvalidInput; }
	}
	OutBytes = HeaderBytes + CellBytes * Cells.size();
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialExposureCodec::Write(const FSpatialExposureRaster& Raster, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	std::size_t Required = 0;
	const auto Status = Measure(Raster, Required);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Bytes.size() < Required) { return ESpatialStatus::Capacity; }
	FExposureCodecWriter Writer{Bytes};
	Writer.Put(ExposureCodecMagic, 4); Writer.Put(ExposureCodecVersion, 2);
	static_cast<void>(FSpatialProviderRevisionCodec::Encode(Raster.GetSource(), Bytes.subspan(Writer.Offset, FSpatialProviderRevisionCodec::EncodedBytes)));
	Writer.Offset += FSpatialProviderRevisionCodec::EncodedBytes;
	const auto& Grid = Raster.GetGrid();
	Writer.Put(std::bit_cast<std::uint64_t>(Grid.OriginX), 8);
	Writer.Put(std::bit_cast<std::uint64_t>(Grid.OriginY), 8);
	Writer.Put(std::bit_cast<std::uint64_t>(Grid.CellSize), 8);
	Writer.Put(Grid.Width, 2); Writer.Put(Grid.Height, 2); Writer.Put(Raster.GetCells().size(), 4);
	for (const auto& Cell : Raster.GetCells())
	{
		Writer.Put(std::bit_cast<std::uint32_t>(Cell.Exposure), 4); Writer.Put(static_cast<std::uint8_t>(Cell.bHasExposure), 1);
	}
	OutWritten = Writer.Offset;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialExposureCodec::Validate(std::span<const std::byte> Bytes) noexcept
{
	FSpatialRevision Revision;
	FSpatialExposureGrid Grid;
	std::uint32_t Count = 0;
	return ExposureCodecValidateBytes(Bytes, Revision, Grid, Count);
}
ESpatialStatus FSpatialExposureCodec::MeasureCanonical(std::span<const std::byte> Bytes, FSpatialExposureCapacity& Out) noexcept
{
	if (!Bytes.empty())
	{
		const auto Input = reinterpret_cast<std::uintptr_t>(Bytes.data());
		const auto Output = reinterpret_cast<std::uintptr_t>(&Out);
		if (Input <= Output ? Output - Input < Bytes.size() : Input - Output < sizeof(Out))
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	FSpatialExposureCapacity Candidate;
	const auto Status = ExposureCodecValidateBytes(Bytes, Candidate.Source, Candidate.Grid, Candidate.CellCount);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	const auto CellStorage = std::size_t(Candidate.CellCount) * sizeof(FSpatialExposureCell);
	Candidate.CanonicalBytes = Bytes.size();
	Candidate.RetainedBytes = RuntimeSupport::SharedAllocationSize<FSpatialExposureRaster>() + CellStorage;
	Candidate.ColdPeakBytes = Candidate.RetainedBytes + CellStorage;
	Candidate.AllocationCount = 3;
	Out = Candidate;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialExposureCodec::Load(std::span<const std::byte> Bytes, FSpatialExposureLease& Out) noexcept
{
	FSpatialRevision Revision;
	FSpatialExposureGrid Grid;
	std::uint32_t Count = 0;
	const auto Status = ExposureCodecValidateBytes(Bytes, Revision, Grid, Count);
	if (Status != ESpatialStatus::Ready) { return Status; }
	RuntimeSupport::FBuffer<FSpatialExposureCell> Cells;
	if (!Cells.TryResize(Count)) { return ESpatialStatus::AllocationFailure; }
	FExposureCodecReader Reader{Bytes, HeaderBytes};
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		Cells[Index].Exposure = std::bit_cast<float>(static_cast<std::uint32_t>(Reader.Get(4)));
		Cells[Index].bHasExposure = Reader.Get(1) != 0;
	}
	return FSpatialExposureRaster::Build(Revision, Grid, {Cells.data(), Cells.size()}, Out);
}
bool FSpatialExposureCodec::Equal(const FSpatialExposureRaster& Left, const FSpatialExposureRaster& Right) noexcept
{
	if (Left.GetSource() != Right.GetSource() || !ExposureCodecSameGrid(Left.GetGrid(), Right.GetGrid()) || Left.GetCells().size() != Right.GetCells().size()) { return false; }
	for (std::size_t Index = 0; Index < Left.GetCells().size(); ++Index)
	{
		const auto& A = Left.GetCells()[Index];
		const auto& B = Right.GetCells()[Index];
		if (std::bit_cast<std::uint32_t>(A.Exposure) != std::bit_cast<std::uint32_t>(B.Exposure) || A.bHasExposure != B.bHasExposure) { return false; }
	}
	return true;
}
bool FSpatialExposureCodec::Matches(const FSpatialExposureRaster& Raster, std::span<const std::byte> Bytes) noexcept
{
	FSpatialRevision Revision;
	FSpatialExposureGrid Grid;
	std::uint32_t Count = 0;
	if (ExposureCodecValidateBytes(Bytes, Revision, Grid, Count) != ESpatialStatus::Ready || Raster.GetSource() != Revision
		|| !ExposureCodecSameGrid(Raster.GetGrid(), Grid) || Raster.GetCells().size() != Count) { return false; }
	FExposureCodecReader Reader{Bytes, HeaderBytes};
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto Bits = static_cast<std::uint32_t>(Reader.Get(4));
		const auto Present = Reader.Get(1);
		const auto& Cell = Raster.GetCells()[Index];
		if (std::bit_cast<std::uint32_t>(Cell.Exposure) != Bits || static_cast<std::uint8_t>(Cell.bHasExposure) != Present) { return false; }
	}
	return true;
}
}
