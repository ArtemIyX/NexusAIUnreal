#include "UtilityProfileValidator.h"

#include <algorithm>

namespace Nexus::Utility
{
bool FUtilityProfileValidator::IsFactValid(const FUtilityProfileFact& Fact) noexcept
{
	using FType = EUtilityFactType;
	using FUnit = EUtilityFactUnit;
	if (Fact.Unit > FUnit::Metres || Fact.Source > EUtilityFactSource::Personality
		|| !Fact.Accepts(Fact.Minimum) || !Fact.Accepts(Fact.Maximum) || Fact.Minimum >= Fact.Maximum
		|| (Fact.bHasDefault ? !Fact.Accepts(Fact.DefaultValue) : Fact.DefaultValue != 0.0))
	{
		return false;
	}
	if (Fact.Type == FType::Bool)
	{
		return Fact.Unit == FUnit::Unitless && Fact.Source != EUtilityFactSource::Personality;
	}
	if (Fact.Source == EUtilityFactSource::Personality)
	{
		return Fact.Type == FType::Float32 && Fact.Unit == FUnit::Fraction && !Fact.bIsSafety
			&& IsFraction(Fact.Minimum) && IsFraction(Fact.Maximum);
	}
	if (Fact.Unit == FUnit::Fraction)
	{
		return Fact.Type == FType::Float32 && IsFraction(Fact.Minimum) && IsFraction(Fact.Maximum);
	}
	return Fact.Type != FType::Int32 || Fact.Unit == FUnit::Unitless || Fact.Unit == FUnit::Count;
}

bool FUtilityProfileValidator::IsOptionValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option) noexcept
{
	if (Option.HfsmStateId == 0 || Option.Target > EUtilityTargetBinding::SanitizedTarget
		|| !IsFraction(Option.MinWeight) || !IsFraction(Option.MaxWeight)
		|| !(Option.Weight >= Option.MinWeight && Option.Weight <= Option.MaxWeight) || !IsFraction(Option.Inertia)
		|| !IsFraction(Option.MinPersonalityMultiplier) || !IsFraction(Option.MaxPersonalityMultiplier)
		|| Option.MinPersonalityMultiplier > Option.MaxPersonalityMultiplier
		|| Option.ConsiderationCount > Option.Considerations.size())
	{
		return false;
	}
	if (Option.PersonalityFactId != 0)
	{
		const FUtilityProfileFact* Fact = Profile.FindFact(Option.PersonalityFactId);
		if (!Fact || Fact->Source != EUtilityFactSource::Personality)
		{
			return false;
		}
	}
	else if (Option.MinPersonalityMultiplier != 1.0F || Option.MaxPersonalityMultiplier != 1.0F)
	{
		return false;
	}
	for (const FUtilityProfileBucket& Bucket : Profile.GetBuckets())
	{
		if (Bucket.Id == Option.BucketId)
		{
			return true;
		}
	}
	return false;
}

bool FUtilityProfileValidator::IsGateValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option) noexcept
{
	if (Option.Gate == EUtilityGateMode::Always)
	{
		return Option.ClauseCount == 0;
	}
	if (Option.Gate > EUtilityGateMode::Any || Option.ClauseCount == 0 || Option.ClauseCount > Option.Clauses.size())
	{
		return false;
	}
	const std::span<const FUtilityGateClause> Clauses = std::span{Option.Clauses}.first(Option.ClauseCount);
	for (FUtilityIndex Index = 0; Index < Clauses.size(); ++Index)
	{
		const FUtilityGateClause& Clause = Clauses[Index];
		const FUtilityProfileFact* Fact = Profile.FindFact(Clause.FactId);
		if (!CanReadFact(Fact, Option.Target) || Clause.Comparison > EUtilityGateComparison::GreaterEqual
			|| (Fact->Type == EUtilityFactType::Bool && Clause.Comparison > EUtilityGateComparison::NotEqual)
			|| !Fact->Accepts(Clause.Operand)
			|| (Index > 0 && !ClauseSortsBefore(Clauses[Index - 1], Clause)))
		{
			return false;
		}
	}
	return true;
}

bool FUtilityProfileValidator::IsConsiderationValid(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option,
	const FUtilityProfileConsideration& Consideration) noexcept
{
	const FUtilityProfileFact* Fact = Profile.FindFact(Consideration.FactId);
	return CanReadFact(Fact, Option.Target) && !Fact->bIsSafety && Fact->Type != EUtilityFactType::Bool
		&& Consideration.Minimum < Consideration.Maximum
		&& Fact->Accepts(Consideration.Minimum) && Fact->Accepts(Consideration.Maximum)
		&& std::all_of(Consideration.Samples.begin(), Consideration.Samples.end(), &FUtilityProfileValidator::IsFraction);
}

bool FUtilityProfileValidator::CanReadFact(const FUtilityProfileFact* Fact, EUtilityTargetBinding Target) noexcept
{
	return Fact && (Fact->Source != EUtilityFactSource::SanitizedTarget || Target == EUtilityTargetBinding::SanitizedTarget);
}

bool FUtilityProfileValidator::IsFallbackValid(const FUtilityCookedProfile& Profile) noexcept
{
	const FUtilityProfileOption* Fallback = Profile.FindOption(Profile.GetSettings().FallbackOptionId);
	const std::span<const FUtilityProfileBucket> Buckets = Profile.GetBuckets();
	if (!Fallback || Buckets.empty() || Fallback->BucketId != Buckets.back().Id || Buckets.back().Threshold != 0.0
		|| Fallback->Weight <= 0.0F || Fallback->ConsiderationCount != 0 || Fallback->Gate != EUtilityGateMode::Always
		|| Fallback->Target != EUtilityTargetBinding::None || Fallback->PersonalityFactId != 0 || Fallback->CooldownTicks != 0)
	{
		return false;
	}
	for (const FUtilityProfileOption& Option : Profile.GetOptions())
	{
		if (Option.BucketId == Fallback->BucketId && Option.Id != Fallback->Id)
		{
			return false;
		}
	}
	return true;
}
}
