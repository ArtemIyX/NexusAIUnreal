#pragma once

#include "Blackboard/Data/Enums/BlackboardValueType.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Nexus::Blackboard
{
class FBlackboardEncoding
{
public:
	static constexpr FBlackboardSize BoolSize = 1;
	static constexpr FBlackboardSize WordSize = 4;
	static constexpr unsigned BitsPerByte = 8;
	static constexpr std::uint32_t ByteMask = 0xFF;

	[[nodiscard]] static FBlackboardSize GetSize(EBlackboardValueType Type) noexcept;
	[[nodiscard]] static bool IsFinite(float Value) noexcept;
	static void StoreWord(std::byte* Destination, std::uint32_t Bits) noexcept;
	[[nodiscard]] static std::uint32_t LoadWord(const std::byte* Source) noexcept;
	[[nodiscard]] static std::int32_t LoadInt32(const std::byte* Source) noexcept
	{
		if constexpr (std::endian::native == std::endian::little)
		{
			std::int32_t Value = 0;
			std::memcpy(&Value, Source, sizeof(Value));
			return Value;
		}
		else
		{
			return std::bit_cast<std::int32_t>(LoadWord(Source));
		}
	}
	static void StoreDefault(
		std::byte* Destination, EBlackboardValueType Type, const FBlackboardDefaultValue& Default) noexcept;
};
}
