#include "Spatial/SpatialOverwatchDefinitionCodec.h"
#include "SpatialQueryWire.h"

#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
namespace
{
constexpr std::uint32_t OverwatchDefinitionCodecMagic = 0x574F534E;
constexpr std::uint16_t OverwatchDefinitionCodecVersion = 1;
using FOverwatchDefinitionCodecBytes = decltype(FSpatialOverwatchDefinitionValue::Bytes);

template <std::unsigned_integral T>
void OverwatchDefinitionCodecWrite(FOverwatchDefinitionCodecBytes& Bytes, std::size_t& Cursor, T Value) noexcept
{
	for (std::size_t Index = 0; Index < sizeof(T); ++Index)
	{
		Bytes[Cursor++] = static_cast<std::byte>((Value >> (Index * 8)) & 0xFF);
	}
}
template <std::unsigned_integral T>
T OverwatchDefinitionCodecRead(std::span<const std::byte> Bytes, std::size_t& Cursor) noexcept
{
	std::uint64_t Value = 0;
	for (std::size_t Index = 0; Index < sizeof(T); ++Index)
	{
		Value |= std::to_integer<std::uint64_t>(Bytes[Cursor++]) << (Index * 8);
	}
	return static_cast<T>(Value);
}
FOverwatchDefinitionCodecBytes OverwatchDefinitionCodecEncode(const FSpatialOverwatchDefinition& Input) noexcept
{
	static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == sizeof(std::uint64_t));
	static_assert(FSpatialOverwatchDefinition::MaxCandidates <= UINT16_MAX
		&& FSpatialOverwatchDefinition::MaxRays <= UINT16_MAX && FSpatialLimits::MaxSearchNodes <= UINT32_MAX);
	FOverwatchDefinitionCodecBytes Bytes{};
	std::size_t Cursor = 0;
	OverwatchDefinitionCodecWrite(Bytes, Cursor, OverwatchDefinitionCodecMagic);
	OverwatchDefinitionCodecWrite(Bytes, Cursor, OverwatchDefinitionCodecVersion);
	OverwatchDefinitionCodecWrite(Bytes, Cursor, Input.Id);
	for (double Value : {Input.Radius, Input.MaxPathCost, Input.MinVisibleFraction, Input.EyeHeight, Input.ProjectionDistance})
	{
		OverwatchDefinitionCodecWrite(Bytes, Cursor, std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
	}
	OverwatchDefinitionCodecWrite(Bytes, Cursor, static_cast<std::uint16_t>(Input.ResultLimit));
	OverwatchDefinitionCodecWrite(Bytes, Cursor, static_cast<std::uint16_t>(Input.RayLimit));
	OverwatchDefinitionCodecWrite(Bytes, Cursor, static_cast<std::uint32_t>(Input.SearchNodeLimit));
	return Bytes;
}
}
ESpatialStatus FSpatialOverwatchDefinitionCodec::Cook(const FSpatialOverwatchDefinition& Input, FSpatialOverwatchDefinitionValue& Out) noexcept
{
	return Input.IsValid() ? Decode(OverwatchDefinitionCodecEncode(Input), Out) : ESpatialStatus::InvalidInput;
}
ESpatialStatus FSpatialOverwatchDefinitionCodec::Decode(std::span<const std::byte> Input, FSpatialOverwatchDefinitionValue& Out) noexcept
{
	std::size_t Cursor = 0;
	if (Input.size() != EncodedBytes || OverwatchDefinitionCodecRead<std::uint32_t>(Input, Cursor) != OverwatchDefinitionCodecMagic)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (OverwatchDefinitionCodecRead<std::uint16_t>(Input, Cursor) != OverwatchDefinitionCodecVersion)
	{
		return ESpatialStatus::UnsupportedVersion;
	}
	FSpatialOverwatchDefinitionValue Candidate;
	auto& Definition = Candidate.Definition;
	Definition.Id = OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor);
	Definition.Radius = std::bit_cast<double>(OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor));
	Definition.MaxPathCost = std::bit_cast<double>(OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor));
	Definition.MinVisibleFraction = std::bit_cast<double>(OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor));
	Definition.EyeHeight = std::bit_cast<double>(OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor));
	Definition.ProjectionDistance = std::bit_cast<double>(OverwatchDefinitionCodecRead<std::uint64_t>(Input, Cursor));
	Definition.ResultLimit = OverwatchDefinitionCodecRead<std::uint16_t>(Input, Cursor);
	Definition.RayLimit = OverwatchDefinitionCodecRead<std::uint16_t>(Input, Cursor);
	Definition.SearchNodeLimit = OverwatchDefinitionCodecRead<std::uint32_t>(Input, Cursor);
	if (!Definition.IsValid() || !std::ranges::equal(OverwatchDefinitionCodecEncode(Definition), Input))
	{
		return ESpatialStatus::InvalidInput;
	}
	std::ranges::copy(Input, Candidate.Bytes.begin());
	Candidate.Revision = FSpatialQueryWire::ContentRevision(Candidate.Bytes);
	Out = Candidate;
	return ESpatialStatus::Ready;
}
}
