#pragma once

#include "Blackboard/Data/Enums/BlackboardValueType.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <cstddef>
#include <cstdint>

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
	static void StoreDefault(
		std::byte* Destination, EBlackboardValueType Type, const FBlackboardDefaultValue& Default) noexcept;
};
}
