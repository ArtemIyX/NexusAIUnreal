#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace Nexus::Utility
{
struct FUtilityFactKeyName
{
	void Assign(char Prefix, std::uint32_t Id) noexcept;
	[[nodiscard]] std::string_view View() const noexcept { return {Buffer.data(), Size}; }

	static constexpr char ValuePrefix = 'V';
	static constexpr char AvailablePrefix = 'A';

private:
	static constexpr std::size_t MaxChars = 11;
	std::array<char, MaxChars> Buffer{};
	std::size_t Size = 0;
};
}
