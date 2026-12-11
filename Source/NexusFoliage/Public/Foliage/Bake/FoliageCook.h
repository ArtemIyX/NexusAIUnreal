#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "Foliage/Data/Structs/FoliageCookLimits.h"
#include "Foliage/FoliageApi.h"
#include <span>

namespace Nexus::Foliage
{
class FFoliageCook
{
public:
	static constexpr std::uint16_t FormatVersion = 1;

	[[nodiscard]] static NEXUSFOLIAGE_API EFoliageBuildStatus Encode(
		const FFoliageCookedData& Data, const FFoliageCookLimits& Limits, std::vector<std::byte>& Output) noexcept;
	[[nodiscard]] static NEXUSFOLIAGE_API EFoliageBuildStatus Decode(
		std::span<const std::byte> Bytes, const FFoliageCookLimits& Limits, FFoliageCookedData& Output) noexcept;
};
}
