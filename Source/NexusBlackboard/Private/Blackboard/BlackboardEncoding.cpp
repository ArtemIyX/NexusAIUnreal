#include "BlackboardEncoding.h"

#include <bit>
#include <limits>

namespace Nexus::Blackboard
{
static_assert(sizeof(float) == FBlackboardEncoding::WordSize && std::numeric_limits<float>::is_iec559);

FBlackboardSize FBlackboardEncoding::GetSize(const EBlackboardValueType Type) noexcept
{
	switch (Type)
	{
		case EBlackboardValueType::Bool:
			return BoolSize;
		case EBlackboardValueType::Int32:
		case EBlackboardValueType::Float32:
			return WordSize;
	}
	return 0;
}

bool FBlackboardEncoding::IsFinite(const float Value) noexcept
{
	constexpr std::uint32_t ExponentMask = 0x7F800000;
	return (std::bit_cast<std::uint32_t>(Value) & ExponentMask) != ExponentMask;
}

void FBlackboardEncoding::StoreWord(std::byte* const Destination, const std::uint32_t Bits) noexcept
{
	for (unsigned Index = 0; Index < WordSize; ++Index)
	{
		Destination[Index] = static_cast<std::byte>((Bits >> (Index * BitsPerByte)) & ByteMask);
	}
}

std::uint32_t FBlackboardEncoding::LoadWord(const std::byte* const Source) noexcept
{
	std::uint32_t Bits = 0;
	for (unsigned Index = 0; Index < WordSize; ++Index)
	{
		Bits |= std::to_integer<std::uint32_t>(Source[Index]) << (Index * BitsPerByte);
	}
	return Bits;
}

void FBlackboardEncoding::StoreDefault(
	std::byte* const Destination, const EBlackboardValueType Type, const FBlackboardDefaultValue& Default) noexcept
{
	switch (Type)
	{
		case EBlackboardValueType::Bool:
			*Destination = static_cast<std::byte>(std::get<bool>(Default));
			break;
		case EBlackboardValueType::Int32:
			StoreWord(Destination, std::bit_cast<std::uint32_t>(std::get<std::int32_t>(Default)));
			break;
		case EBlackboardValueType::Float32:
			StoreWord(Destination, std::bit_cast<std::uint32_t>(std::get<float>(Default)));
			break;
	}
}
}
