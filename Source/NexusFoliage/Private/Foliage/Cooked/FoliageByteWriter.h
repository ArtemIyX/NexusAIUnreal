#pragma once

#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "Foliage/Data/Structs/FoliageVector.h"
#include <bit>
#include <cstddef>
#include <cstdint>

namespace Nexus::Foliage
{
class FFoliageByteWriter
{
public:
	explicit FFoliageByteWriter(FFoliageCookedBytes& Bytes) noexcept
		: Bytes(Bytes)
	{
	}

	template <typename T>
	void Write(T Value)
	{
		for (std::size_t Index = 0; Index < sizeof(T); ++Index)
		{
			Bytes.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(Value & 0xFFu)));
			Value = static_cast<T>(Value >> 8u);
		}
	}

	void WriteDouble(const double Value)
	{
		Write(std::bit_cast<std::uint64_t>(Value == 0.0 ? 0.0 : Value));
	}

	void WriteVector(const FFoliageVector& Value)
	{
		WriteDouble(Value.X);
		WriteDouble(Value.Y);
		WriteDouble(Value.Z);
	}

private:
	FFoliageCookedBytes& Bytes;
};
}
