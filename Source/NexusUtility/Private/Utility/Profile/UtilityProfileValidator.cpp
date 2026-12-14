#include "UtilityProfileValidator.h"

#include <bit>
#include <tuple>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityProfileValidator::Validate(const FUtilityCookedProfile& Profile) noexcept
{
	const FUtilityProfileSettings& Settings = Profile.GetSettings();
	if (Settings.Id == 0 || !IsSelectionValid(Settings))
	{
		return {EUtilityProfileStatus::InvalidSelection, Settings.Id};
	}
	if (Settings.LayoutAbi == 0 || Settings.LayoutHash == 0)
	{
		return {EUtilityProfileStatus::InvalidLayout, Settings.Id};
	}
	std::uint32_t PreviousFactId = 0;
	for (const FUtilityProfileFact& Fact : Profile.GetFacts())
	{
		if (Fact.Id <= PreviousFactId || !IsFactValid(Fact))
		{
			return {EUtilityProfileStatus::InvalidFact, Fact.Id};
		}
		PreviousFactId = Fact.Id;
	}
	const std::span<const FUtilityProfileBucket> Buckets = Profile.GetBuckets();
	for (FUtilityIndex Index = 0; Index < Buckets.size(); ++Index)
	{
		const FUtilityProfileBucket& Bucket = Buckets[Index];
		if (Bucket.Id == 0 || !IsFraction(Bucket.Threshold) || (Index > 0 && Buckets[Index - 1].Rank <= Bucket.Rank))
		{
			return {EUtilityProfileStatus::InvalidBucket, Bucket.Id};
		}
		for (const FUtilityProfileBucket& Previous : Buckets.first(Index))
		{
			if (Previous.Id == Bucket.Id)
			{
				return {EUtilityProfileStatus::InvalidBucket, Bucket.Id};
			}
		}
	}
	const std::span<const FUtilityProfileOption> Options = Profile.GetOptions();
	for (FUtilityIndex Index = 0; Index < Options.size(); ++Index)
	{
		const FUtilityProfileOption& Option = Options[Index];
		if (Option.Id == 0 || (Index > 0 && Options[Index - 1].Id >= Option.Id) || !IsOptionValid(Profile, Option))
		{
			return {EUtilityProfileStatus::InvalidOption, Option.Id};
		}
		for (const FUtilityProfileOption& Previous : Options.first(Index))
		{
			if (Previous.HfsmStateId == Option.HfsmStateId)
			{
				return {EUtilityProfileStatus::InvalidOption, Option.Id};
			}
		}
		if (!IsGateValid(Profile, Option))
		{
			return {EUtilityProfileStatus::InvalidGate, Option.Id};
		}
		for (const FUtilityProfileConsideration& Consideration :
			std::span{Option.Considerations}.first(Option.ConsiderationCount))
		{
			if (!IsConsiderationValid(Profile, Option, Consideration))
			{
				return {EUtilityProfileStatus::InvalidConsideration, Option.Id};
			}
		}
	}
	if (!IsFallbackValid(Profile))
	{
		return {EUtilityProfileStatus::InvalidFallback, Settings.FallbackOptionId};
	}
	return {};
}

bool FUtilityProfileValidator::FactSortsBefore(const FUtilityProfileFact& First, const FUtilityProfileFact& Second) noexcept
{
	return First.Id < Second.Id;
}

bool FUtilityProfileValidator::BucketSortsBefore(const FUtilityProfileBucket& First,
	const FUtilityProfileBucket& Second) noexcept
{
	return First.Rank > Second.Rank;
}

bool FUtilityProfileValidator::OptionSortsBefore(const FUtilityProfileOption& First,
	const FUtilityProfileOption& Second) noexcept
{
	return First.Id < Second.Id;
}

bool FUtilityProfileValidator::ClauseSortsBefore(const FUtilityGateClause& First, const FUtilityGateClause& Second) noexcept
{
	const std::uint64_t FirstBits = std::bit_cast<std::uint64_t>(First.Operand == 0.0 ? 0.0 : First.Operand);
	const std::uint64_t SecondBits = std::bit_cast<std::uint64_t>(Second.Operand == 0.0 ? 0.0 : Second.Operand);
	return std::tie(First.FactId, First.Comparison, FirstBits) < std::tie(Second.FactId, Second.Comparison, SecondBits);
}

bool FUtilityProfileValidator::IsSelectionValid(const FUtilityProfileSettings& Settings) noexcept
{
	if (!IsFraction(Settings.SwitchMargin) || !IsFraction(Settings.TopWindow))
	{
		return false;
	}
	switch (Settings.Selection)
	{
	case EUtilitySelectionMode::Best:
		return Settings.TopCount == 1 && Settings.TopWindow == 0.0F;
	case EUtilitySelectionMode::WeightedTopN:
		return Settings.TopCount > 1 && Settings.TopCount <= FUtilityProfileLimits::MaxOptions;
	}
	return false;
}

bool FUtilityProfileValidator::IsFraction(double Value) noexcept
{
	return Value >= 0.0 && Value <= 1.0;
}
}
