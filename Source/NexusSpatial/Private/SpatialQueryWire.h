#pragma once

#include "Spatial/SpatialCookedQuery.h"
#include <bit>
#include <concepts>

namespace Nexus::Spatial
{
class FSpatialQueryWire
{
public:
	[[nodiscard]] static FSpatialCookedQuery::FPayload Encode(const FSpatialQueryDefinition& Definition) noexcept;
	[[nodiscard]] static ESpatialStatus Decode(std::span<const std::byte> Bytes, FSpatialQueryDefinition& Out) noexcept;
	[[nodiscard]] static std::uint64_t ContentRevision(std::span<const std::byte> Bytes) noexcept;

private:
	static constexpr std::uint32_t Magic = 0x5451534E; // NSQT in wire order.
	static constexpr std::uint8_t FallbackFlag = 1;

	template <std::unsigned_integral T>
	static void Write(FSpatialCookedQuery::FPayload& Bytes, std::size_t& Cursor, T Value) noexcept
	{
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Bytes[Cursor++] = static_cast<std::byte>((Value >> (Index * 8)) & 0xFF);
		}
	}

	template <std::unsigned_integral T>
	[[nodiscard]] static T Read(std::span<const std::byte> Bytes, std::size_t& Cursor) noexcept
	{
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Value |= std::to_integer<std::uint64_t>(Bytes[Cursor++]) << (Index * 8);
		}
		return static_cast<T>(Value);
	}

	static void WriteDouble(FSpatialCookedQuery::FPayload& Bytes, std::size_t& Cursor, double Value) noexcept;
	[[nodiscard]] static double ReadDouble(std::span<const std::byte> Bytes, std::size_t& Cursor) noexcept;
};
}
