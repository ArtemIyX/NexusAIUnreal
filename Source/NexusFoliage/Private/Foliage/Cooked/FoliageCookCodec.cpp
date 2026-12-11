#include "Cooked/FoliageCookCodec.h"
#include "Cooked/FoliageByteReader.h"
#include "Cooked/FoliageByteWriter.h"
#include "Geometry/FoliageGeometry.h"
#include <limits>

namespace Nexus::Foliage
{
std::uint64_t FFoliageCookCodec::Hash(const std::span<const std::byte> Bytes) noexcept
{
	std::uint64_t Value = FnvOffset;
	for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
	{
		if (Index < HashOffset || Index >= HashOffset + sizeof(Value))
		{
			Value ^= std::to_integer<std::uint64_t>(Bytes[Index]);
		}
		Value *= FnvPrime;
	}
	return Value;
}

void FFoliageCookCodec::Seal(std::vector<std::byte>& Bytes) noexcept
{
	std::uint64_t Value = Hash(Bytes);
	for (std::size_t Index = 0; Index < sizeof(Value); ++Index)
	{
		Bytes[HashOffset + Index] = static_cast<std::byte>(static_cast<std::uint8_t>(Value & 0xFFu));
		Value >>= 8u;
	}
}

bool FFoliageCookCodec::SetOffsets(FFoliageCookLayout& L, const FFoliageCookLimits& Limits) noexcept
{
	const std::uint64_t Instances = FFoliageCookLayout::HeaderBytes
		+ static_cast<std::uint64_t>(L.ProfileCount) * FFoliageCookLayout::ProfileBytes;
	const std::uint64_t Tiles = Instances + static_cast<std::uint64_t>(L.InstanceCount) * FFoliageCookLayout::InstanceBytes;
	const std::uint64_t End = Tiles + static_cast<std::uint64_t>(L.TileCount) * FFoliageCookLayout::TileBytes;
	if (L.ProfileCount > Limits.MaxProfiles || L.InstanceCount > Limits.MaxInstances || L.TileCount > Limits.MaxTiles
		|| End > Limits.MaxBytes || End > std::numeric_limits<std::uint32_t>::max())
	{
		return false;
	}
	L.InstanceOffset = static_cast<std::uint32_t>(Instances);
	L.TileOffset = static_cast<std::uint32_t>(Tiles);
	L.End = static_cast<std::uint32_t>(End);
	return true;
}

void FFoliageCookCodec::WriteHeader(const FFoliageCookLayout& L, std::vector<std::byte>& Bytes)
{
	FFoliageByteWriter Writer(Bytes);
	Writer.Write(FFoliageCookLayout::Magic);
	Writer.Write(FFoliageCook::FormatVersion);
	Writer.Write(std::uint16_t{0});
	Writer.Write(std::uint64_t{0});
	Writer.Write(L.ProfileOffset);
	Writer.Write(L.ProfileCount);
	Writer.Write(L.InstanceOffset);
	Writer.Write(L.InstanceCount);
	Writer.Write(L.TileOffset);
	Writer.Write(L.TileCount);
	Writer.WriteDouble(L.Grid.CellSizeMetres);
	Writer.Write(L.Grid.TileSideCells);
	Bytes.resize(FFoliageCookLayout::HeaderBytes);
}

EFoliageBuildStatus FFoliageCookCodec::ReadHeader(
	const std::span<const std::byte> Bytes, const FFoliageCookLimits& Limits, FFoliageCookLayout& Layout) noexcept
{
	if (Bytes.size() < FFoliageCookLayout::HeaderBytes)
	{
		return EFoliageBuildStatus::CorruptData;
	}
	FFoliageByteReader Reader(Bytes);
	if (Reader.Read<std::uint32_t>() != FFoliageCookLayout::Magic)
	{
		return EFoliageBuildStatus::CorruptData;
	}
	if (Reader.Read<std::uint16_t>() != FFoliageCook::FormatVersion || Reader.Read<std::uint16_t>() != 0)
	{
		return EFoliageBuildStatus::UnsupportedVersion;
	}
	const std::uint64_t FileHash = Reader.Read<std::uint64_t>();
	const std::uint32_t ProfileOffset = Reader.Read<std::uint32_t>();
	Layout.ProfileCount = Reader.Read<std::uint32_t>();
	const std::uint32_t InstanceOffset = Reader.Read<std::uint32_t>();
	Layout.InstanceCount = Reader.Read<std::uint32_t>();
	const std::uint32_t TileOffset = Reader.Read<std::uint32_t>();
	Layout.TileCount = Reader.Read<std::uint32_t>();
	if (!SetOffsets(Layout, Limits))
	{
		return EFoliageBuildStatus::Capacity;
	}
	Layout.Grid.CellSizeMetres = Reader.ReadDouble();
	Layout.Grid.TileSideCells = Reader.Read<std::uint32_t>();
	if (ProfileOffset != Layout.ProfileOffset || InstanceOffset != Layout.InstanceOffset || TileOffset != Layout.TileOffset
		|| Layout.End != Bytes.size() || Reader.Read<std::uint32_t>() != 0 || Reader.Read<std::uint64_t>() != 0
		|| FileHash != Hash(Bytes) || !FFoliageGeometry::IsGridLayout(Layout.Grid))
	{
		return EFoliageBuildStatus::CorruptData;
	}
	return EFoliageBuildStatus::Ready;
}
}
