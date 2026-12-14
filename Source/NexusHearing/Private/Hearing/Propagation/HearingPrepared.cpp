#include "HearingPrepared.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Hearing
{
bool FHearingPrepared::IsValidConfig(const FHearingConfig& Config, const std::size_t CategoryCount) noexcept
{
	// These bounds leave squared coordinate deltas and the complete dB expression finite.
	constexpr double MaxCoordinateM = 1.0e18;
	constexpr double MaxConfiguredLevelDb = 1.0e12;
	constexpr double MinReferenceM = 1.0e-6;
	constexpr FHearingCategoryId MaxCategory = (std::numeric_limits<FHearingCategoryId>::max)();
	return Config.MaxCategories != 0 && Config.MaxCategories <= MaxCategory && CategoryCount <= Config.MaxCategories
		&& Config.MaxPairs != 0 && Config.MaxAbsCoordinateM > 0.0 && Config.MaxAbsCoordinateM <= MaxCoordinateM
		&& Config.MaxAbsSourceDb >= 0.0 && Config.MaxAbsSourceDb <= MaxConfiguredLevelDb && Config.MaxPathLossDb >= 0.0
		&& Config.MaxPathLossDb <= MaxConfiguredLevelDb && Config.ReferenceDistanceM >= MinReferenceM
		&& Config.ReferenceDistanceM <= MaxCoordinateM
		&& Config.TerrainPolicy <= EHearingTerrainPolicy::FallbackToDistance;
}

bool FHearingPrepared::IsValidCategory(const FHearingCategory& Category, const FHearingConfig& Config) noexcept
{
	constexpr double MinRangeM = 1.0e-6;
	constexpr double MaxRangeM = 1.0e18;
	constexpr double MaxAbsorptionDbPerM = 1.0e6;
	return Category.Id != 0 && Category.Band <= EHearingBand::High && Category.MaxRangeM >= MinRangeM
		&& Category.MaxRangeM <= MaxRangeM && Category.AbsorptionDbPerM >= 0.0
		&& Category.AbsorptionDbPerM <= MaxAbsorptionDbPerM && Category.DiffractionLossDb >= 0.0
		&& Category.DiffractionLossDb <= Config.MaxPathLossDb;
}

bool FHearingPrepared::IsCategoryBefore(const FHearingCategory& Left, const FHearingCategory& Right) noexcept
{
	return Left.Id < Right.Id;
}

bool FHearingPrepared::IsCategoryBeforeId(const FHearingCategory& Left, const FHearingCategoryId Id) noexcept
{
	return Left.Id < Id;
}

EHearingStatus FHearingPrepared::Prepare(
	const FHearingConfig& InConfig, const std::span<const FHearingCategory> InCategories) noexcept
{
	for (const FHearingCategory& Category : InCategories)
	{
		if (!IsValidCategory(Category, InConfig))
		{
			return EHearingStatus::InvalidConfig;
		}
	}
	Config = InConfig;
	if (!Categories.TryAssign(InCategories.begin(), InCategories.end()))
	{
		return EHearingStatus::AllocationFailure;
	}
	std::sort(Categories.begin(), Categories.end(), IsCategoryBefore);
	for (std::size_t Index = 1; Index < Categories.size(); ++Index)
	{
		if (Categories[Index - 1].Id == Categories[Index].Id)
		{
			return EHearingStatus::InvalidConfig;
		}
	}
	return EHearingStatus::Ok;
}

FHearingCount FHearingPrepared::FindCategory(const FHearingCategoryId Id) const noexcept
{
	const RuntimeSupport::FBuffer<FHearingCategory>::const_iterator Found =
		std::lower_bound(Categories.begin(), Categories.end(), Id, IsCategoryBeforeId);
	if (Found == Categories.end() || Found->Id != Id)
	{
		return static_cast<FHearingCount>(Categories.size());
	}
	return static_cast<FHearingCount>(Found - Categories.begin());
}
} // namespace Nexus::Hearing
