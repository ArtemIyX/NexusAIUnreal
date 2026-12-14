#pragma once

#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <span>

namespace Nexus::Hearing
{
class FHearingPrepared
{
public:
	[[nodiscard]] static bool IsValidConfig(const FHearingConfig& Config, std::size_t CategoryCount) noexcept;
	[[nodiscard]] EHearingStatus Prepare(const FHearingConfig& Config, std::span<const FHearingCategory> Categories) noexcept;
	[[nodiscard]] FHearingCount FindCategory(FHearingCategoryId Id) const noexcept;
	[[nodiscard]] std::span<const FHearingCategory> GetCategories() const noexcept
	{
		return Categories;
	}
	[[nodiscard]] const FHearingConfig& GetConfig() const noexcept
	{
		return Config;
	}

	[[nodiscard]] static bool IsValidCategory(const FHearingCategory& Category, const FHearingConfig& Config) noexcept;

private:
	[[nodiscard]] static bool IsCategoryBefore(const FHearingCategory& Left, const FHearingCategory& Right) noexcept;
	[[nodiscard]] static bool IsCategoryBeforeId(const FHearingCategory& Left, FHearingCategoryId Id) noexcept;

	FHearingConfig Config;
	RuntimeSupport::FBuffer<FHearingCategory> Categories;
};
} // namespace Nexus::Hearing
