#pragma once

#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"

#include <span>
#include <vector>

namespace Nexus::Hearing
{
class FHearingPrepared
{
public:
	[[nodiscard]] static bool IsValidConfig(const FHearingConfig& Config, std::size_t CategoryCount) noexcept;
	[[nodiscard]] bool Prepare(const FHearingConfig& Config, std::span<const FHearingCategory> Categories);
	[[nodiscard]] FHearingCount FindCategory(FHearingCategoryId Id) const noexcept;
	[[nodiscard]] std::span<const FHearingCategory> GetCategories() const noexcept { return Categories; }
	[[nodiscard]] const FHearingConfig& GetConfig() const noexcept { return Config; }

private:
	[[nodiscard]] static bool IsValidCategory(const FHearingCategory& Category, const FHearingConfig& Config) noexcept;
	[[nodiscard]] static bool IsCategoryBefore(const FHearingCategory& Left, const FHearingCategory& Right) noexcept;
	[[nodiscard]] static bool IsCategoryBeforeId(const FHearingCategory& Left, FHearingCategoryId Id) noexcept;

	FHearingConfig Config;
	std::vector<FHearingCategory> Categories;
};
}
