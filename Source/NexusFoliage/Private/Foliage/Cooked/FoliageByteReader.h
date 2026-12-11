#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Foliage
{
class FFoliageByteReader
{
public:
	explicit FFoliageByteReader(const std::span<const std::byte> Bytes) noexcept : Bytes(Bytes) {}

	// Callers preflight each complete fixed-width section before reading it.
	template <typename T>
	[[nodiscard]] T Read() noexcept
	{
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Value |= std::to_integer<std::uint64_t>(Bytes[Cursor++]) << (8u * Index);
		}
		return static_cast<T>(Value);
	}

	[[nodiscard]] double ReadDouble() noexcept
	{
		return std::bit_cast<double>(Read<std::uint64_t>());
	}

	[[nodiscard]] FFoliageVector ReadVector() noexcept
	{
		return {ReadDouble(), ReadDouble(), ReadDouble()};
	}

private:
	std::span<const std::byte> Bytes;
	std::size_t Cursor = 0;
};
}
