#pragma once

#include "Foliage/Bake/FoliageCook.h"
#include "Cooked/FoliageCookLayout.h"

namespace Nexus::Foliage
{
class FFoliageCookCodec
{
public:
	[[nodiscard]] static bool SetOffsets(FFoliageCookLayout& Layout, const FFoliageCookLimits& Limits) noexcept;
	static void WriteHeader(const FFoliageCookLayout& Layout, std::vector<std::byte>& Bytes);
	[[nodiscard]] static EFoliageBuildStatus ReadHeader(
		std::span<const std::byte> Bytes, const FFoliageCookLimits& Limits, FFoliageCookLayout& Layout) noexcept;

	static void Seal(std::vector<std::byte>& Bytes) noexcept;

private:
	[[nodiscard]] static std::uint64_t Hash(std::span<const std::byte> Bytes) noexcept;
	static constexpr std::size_t HashOffset = 8;
	static constexpr std::uint64_t FnvOffset = 14695981039346656037ull;
	static constexpr std::uint64_t FnvPrime = 1099511628211ull;
};
}
