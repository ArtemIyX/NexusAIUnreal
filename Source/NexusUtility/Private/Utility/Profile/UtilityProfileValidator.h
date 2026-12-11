#pragma once

#include "Utility/Profile/UtilityCookedProfile.h"
#include "Utility/Profile/UtilityProfileError.h"

namespace Nexus::Utility
{
class FUtilityProfileValidator
{
public:
	[[nodiscard]] static FUtilityProfileError Validate(const FUtilityCookedProfile& Profile) noexcept;
	[[nodiscard]] static bool FactSortsBefore(const FUtilityProfileFact& First, const FUtilityProfileFact& Second) noexcept;
	[[nodiscard]] static bool BucketSortsBefore(const FUtilityProfileBucket& First, const FUtilityProfileBucket& Second) noexcept;
	[[nodiscard]] static bool OptionSortsBefore(const FUtilityProfileOption& First, const FUtilityProfileOption& Second) noexcept;
	[[nodiscard]] static bool ClauseSortsBefore(const FUtilityGateClause& First, const FUtilityGateClause& Second) noexcept;

private:
	[[nodiscard]] static bool IsFactValid(const FUtilityProfileFact& Fact) noexcept;
	[[nodiscard]] static bool IsFallbackValid(const FUtilityCookedProfile& Profile) noexcept;
	[[nodiscard]] static bool IsOptionValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option) noexcept;
	[[nodiscard]] static bool IsGateValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option) noexcept;
	[[nodiscard]] static bool IsConsiderationValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option,
		const FUtilityProfileConsideration& Consideration) noexcept;
	[[nodiscard]] static bool CanReadFact(const FUtilityProfileFact* Fact, EUtilityTargetBinding Target) noexcept;
	[[nodiscard]] static bool IsSelectionValid(const FUtilityProfileSettings& Settings) noexcept;
	[[nodiscard]] static bool IsFraction(double Value) noexcept;
};
}
