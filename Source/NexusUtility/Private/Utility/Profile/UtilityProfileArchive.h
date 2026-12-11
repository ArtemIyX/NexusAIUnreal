#pragma once

#include "Utility/Profile/UtilityProfileLimits.h"

#include <bit>
#include <limits>
#include <span>
#include <type_traits>

namespace Nexus::Utility
{
class FUtilityProfileArchive
{
public:
	FUtilityProfileArchive() noexcept = default;
	explicit FUtilityProfileArchive(std::span<const std::byte> Input) noexcept : ReadBytes(Input), bIsReader(true) {}
	explicit FUtilityProfileArchive(std::span<std::byte> Output) noexcept : WriteBytes(Output) {}

	template <typename T> void Word(T& Value) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		if (!bIsValid || sizeof(T) > GetCapacity() - Position)
		{
			bIsValid = false;
			return;
		}
		if (bIsReader)
		{
			std::uint64_t Bits = 0;
			for (FUtilityIndex Index = 0; Index < sizeof(T); ++Index)
			{
				Bits |= std::to_integer<std::uint64_t>(ReadBytes[Position + Index]) << (Index * BitsPerByte);
			}
			Value = static_cast<T>(Bits);
		}
		else if (!WriteBytes.empty())
		{
			for (FUtilityIndex Index = 0; Index < sizeof(T); ++Index)
			{
				WriteBytes[Position + Index] = static_cast<std::byte>((Value >> (Index * BitsPerByte)) & ByteMask);
			}
		}
		Position += sizeof(T);
	}

	template <typename T> void Enum(T& Value) noexcept
	{
		static_assert(std::is_same_v<std::underlying_type_t<T>, std::uint8_t>);
		std::uint8_t Bytes = static_cast<std::uint8_t>(Value);
		Word(Bytes);
		Value = static_cast<T>(Bytes);
	}

	template <typename T> void Float(T& Value) noexcept
	{
		static_assert(std::numeric_limits<T>::is_iec559);
		using FBits = std::conditional_t<sizeof(T) == sizeof(std::uint32_t), std::uint32_t, std::uint64_t>;
		FBits Bits = std::bit_cast<FBits>(Value == 0 ? T{0} : Value);
		Word(Bits);
		Value = std::bit_cast<T>(Bits);
		if (Value == 0 && Bits != 0)
		{
			bIsValid = false;
		}
	}

	void Bool(bool& Value) noexcept
	{
		std::uint8_t Encoded = Value ? 1 : 0;
		Word(Encoded);
		Value = Encoded != 0;
		bIsValid &= Encoded <= 1;
	}

	[[nodiscard]] FUtilityIndex GetPosition() const noexcept { return Position; }
	[[nodiscard]] bool IsValid() const noexcept { return bIsValid; }

private:
	[[nodiscard]] FUtilityIndex GetCapacity() const noexcept
	{
		if (bIsReader)
		{
			return ReadBytes.size();
		}
		return WriteBytes.empty() ? FUtilityProfileLimits::MaxCookedBytes : WriteBytes.size();
	}

	static constexpr FUtilityIndex BitsPerByte = 8;
	static constexpr std::uint64_t ByteMask = 0xFF;
	std::span<const std::byte> ReadBytes;
	std::span<std::byte> WriteBytes;
	FUtilityIndex Position = 0;
	bool bIsReader = false;
	bool bIsValid = true;
};
}
