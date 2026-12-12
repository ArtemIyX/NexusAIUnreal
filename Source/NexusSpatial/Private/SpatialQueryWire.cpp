#include "SpatialQueryWire.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
void FSpatialQueryWire::WriteDouble(FSpatialCookedQuery::FPayload& Bytes, std::size_t& Cursor, double Value) noexcept
{
	static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == sizeof(std::uint64_t));
	Write(Bytes, Cursor, std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
}

double FSpatialQueryWire::ReadDouble(std::span<const std::byte> Bytes, std::size_t& Cursor) noexcept
{
	return std::bit_cast<double>(Read<std::uint64_t>(Bytes, Cursor));
}

FSpatialCookedQuery::FPayload FSpatialQueryWire::Encode(const FSpatialQueryDefinition& Definition) noexcept
{
	using FQuery = FSpatialCookedQuery;
	static_assert(FQuery::PayloadSize == 4 + 2 + 2 + 8 + 1 + 1 + 5 * 2 + 8 * 8);
	static_assert(FSpatialQueryLimits::MaxCandidates <= UINT16_MAX && FSpatialQueryLimits::MaxResults <= UINT16_MAX
		&& FSpatialQueryLimits::MaxPacketCandidates <= UINT16_MAX && FSpatialQueryLimits::MaxRays <= UINT16_MAX
		&& FSpatialLimits::MaxSearchNodes <= UINT16_MAX);
	FQuery::FPayload Bytes{};
	std::size_t Cursor = 0;
	Write(Bytes, Cursor, Magic);
	Write(Bytes, Cursor, FQuery::FormatVersion);
	Write(Bytes, Cursor, std::uint16_t{0});
	Write(Bytes, Cursor, Definition.Id);
	Write(Bytes, Cursor, static_cast<std::uint8_t>(Definition.Kind));
	Write(Bytes, Cursor, static_cast<std::uint8_t>(Definition.bAllowsNavFallback ? FallbackFlag : 0));
	Write(Bytes, Cursor, static_cast<std::uint16_t>(Definition.CandidateLimit));
	Write(Bytes, Cursor, static_cast<std::uint16_t>(Definition.ResultLimit));
	Write(Bytes, Cursor, static_cast<std::uint16_t>(Definition.TopK));
	Write(Bytes, Cursor, static_cast<std::uint16_t>(Definition.RayLimit));
	Write(Bytes, Cursor, static_cast<std::uint16_t>(Definition.SearchNodeLimit));
	WriteDouble(Bytes, Cursor, Definition.Radius);
	WriteDouble(Bytes, Cursor, Definition.MaxPathCost);
	WriteDouble(Bytes, Cursor, Definition.MinCoverage);
	WriteDouble(Bytes, Cursor, Definition.Weights.Coverage);
	WriteDouble(Bytes, Cursor, Definition.Weights.Protection);
	WriteDouble(Bytes, Cursor, Definition.Weights.Proximity);
	WriteDouble(Bytes, Cursor, Definition.Weights.Path);
	WriteDouble(Bytes, Cursor, Definition.Weights.FiringPose);
	return Bytes;
}

ESpatialStatus FSpatialQueryWire::Decode(std::span<const std::byte> Bytes, FSpatialQueryDefinition& Out) noexcept
{
	using FQuery = FSpatialCookedQuery;
	std::size_t Cursor = 0;
	if (Bytes.size() != FQuery::PayloadSize || Read<std::uint32_t>(Bytes, Cursor) != Magic)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Read<std::uint16_t>(Bytes, Cursor) != FQuery::FormatVersion)
	{
		return ESpatialStatus::UnsupportedVersion;
	}
	if (Read<std::uint16_t>(Bytes, Cursor) != 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialQueryDefinition Definition;
	Definition.Id = Read<std::uint64_t>(Bytes, Cursor);
	Definition.Kind = static_cast<ESpatialQueryKind>(Read<std::uint8_t>(Bytes, Cursor));
	const std::uint8_t Flags = Read<std::uint8_t>(Bytes, Cursor);
	Definition.bAllowsNavFallback = (Flags & FallbackFlag) != 0;
	Definition.CandidateLimit = Read<std::uint16_t>(Bytes, Cursor);
	Definition.ResultLimit = Read<std::uint16_t>(Bytes, Cursor);
	Definition.TopK = Read<std::uint16_t>(Bytes, Cursor);
	Definition.RayLimit = Read<std::uint16_t>(Bytes, Cursor);
	Definition.SearchNodeLimit = Read<std::uint16_t>(Bytes, Cursor);
	Definition.Radius = ReadDouble(Bytes, Cursor);
	Definition.MaxPathCost = ReadDouble(Bytes, Cursor);
	Definition.MinCoverage = ReadDouble(Bytes, Cursor);
	Definition.Weights.Coverage = ReadDouble(Bytes, Cursor);
	Definition.Weights.Protection = ReadDouble(Bytes, Cursor);
	Definition.Weights.Proximity = ReadDouble(Bytes, Cursor);
	Definition.Weights.Path = ReadDouble(Bytes, Cursor);
	Definition.Weights.FiringPose = ReadDouble(Bytes, Cursor);
	if (!Definition.IsValid() || !std::ranges::equal(Encode(Definition), Bytes))
	{
		return ESpatialStatus::InvalidInput;
	}
	Out = Definition;
	return ESpatialStatus::Ready;
}

std::uint64_t FSpatialQueryWire::ContentRevision(std::span<const std::byte> Bytes) noexcept
{
	constexpr std::uint64_t Offset = 14695981039346656037ULL;
	constexpr std::uint64_t Prime = 1099511628211ULL;
	std::uint64_t Revision = Offset;
	for (std::byte Byte : Bytes)
	{
		Revision = (Revision ^ std::to_integer<std::uint64_t>(Byte)) * Prime;
	}
	return Revision != 0 ? Revision : 1;
}
}
