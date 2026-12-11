#include "Utility/UtilityRuntimeEvaluator.h"

#include <cmath>
#include <limits>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityRuntimeEvaluator::BuildRows(const FUtilityRuntimeProfile& Profile,
	const FUtilityRuntimeInput& Input)
{
	using FEligible = std::array<std::uint8_t, FUtilityProfileLimits::MaxOptions>;
	FEligible AgentEligible;
	if (const FUtilityProfileError Error = Profile.EvaluateGates(*Input.Agent, nullptr, AgentEligible))
	{
		return Error;
	}
	std::array<FEligible, MaxTargets> TargetEligibility;
	for (FUtilityIndex Index = 0; Index < Input.Targets.size(); ++Index)
	{
		const FUtilityRuntimeTarget& Target = Input.Targets[Index];
		if (Target.ValidThrough >= Input.Tick && Target.bHasValidFacts)
		{
			if (const FUtilityProfileError Error = Profile.EvaluateGates(*Input.Agent, &Target.Facts, TargetEligibility[Index]))
			{
				return Error;
			}
		}
	}

	const FUtilityCookedProfile& Cooked = Profile.GetCooked();
	const std::span<const FUtilityProfileOption> Options = Cooked.GetOptions();
	for (FUtilityIndex Index = 0; Index < Options.size(); ++Index)
	{
		if (Options[Index].Target == EUtilityTargetBinding::None)
		{
			const EUtilityRejection Reason = AgentEligible[Index] ? EUtilityRejection::None : EUtilityRejection::GateRejected;
			AddRow(Cooked, Input, Index, nullptr, Reason);
			continue;
		}
		if (Input.Targets.empty())
		{
			const EUtilityRejection Reason = Input.bHasTargetSnapshot ? EUtilityRejection::NoTarget
				: EUtilityRejection::TargetUnavailable;
			AddRow(Cooked, Input, Index, nullptr, Reason);
			continue;
		}
		for (FUtilityIndex TargetIndex = 0; TargetIndex < Input.Targets.size(); ++TargetIndex)
		{
			const FUtilityRuntimeTarget& Target = Input.Targets[TargetIndex];
			EUtilityRejection Reason = EUtilityRejection::StaleTarget;
			if (Target.ValidThrough >= Input.Tick)
			{
				Reason = EUtilityRejection::IncompatibleTargetFacts;
				if (Target.bHasValidFacts)
				{
					Reason = TargetEligibility[TargetIndex][Index] ? EUtilityRejection::None : EUtilityRejection::GateRejected;
				}
			}
			AddRow(Cooked, Input, Index, &Target, Reason);
		}
	}
	return {};
}

void FUtilityRuntimeEvaluator::AddRow(const FUtilityCookedProfile& Cooked, const FUtilityRuntimeInput& Input,
	FUtilityIndex OptionIndex, const FUtilityRuntimeTarget* Target, EUtilityRejection Rejection)
{
	const FUtilityProfileOption& Option = Cooked.GetOptions()[OptionIndex];
	const FUtilityIndex First = ConsiderationCount;
	FUtilityValue Weight = Option.Weight;
	if (Rejection == EUtilityRejection::None && Option.PersonalityFactId != 0)
	{
		const FUtilityProfileFact& Trait = *Cooked.FindFact(Option.PersonalityFactId);
		if (const std::optional<double> Value = ReadValue(Cooked, Trait, Input, Target))
		{
			Weight *= std::lerp(Option.MinPersonalityMultiplier, Option.MaxPersonalityMultiplier, static_cast<float>(*Value));
		}
		else
		{
			Rejection = EUtilityRejection::MissingPersonality;
		}
	}
	if (Rejection == EUtilityRejection::None)
	{
		for (const FUtilityOptionCooldown& Cooldown : Input.Cooldowns)
		{
			if (Cooldown.Option == Option.Id && Input.Tick < Cooldown.Until)
			{
				Rejection = EUtilityRejection::Cooldown;
				break;
			}
		}
	}
	for (const FUtilityProfileConsideration& Spec : std::span{Option.Considerations}.first(Option.ConsiderationCount))
	{
		const FUtilityProfileFact& Fact = *Cooked.FindFact(Spec.FactId);
		const std::optional<double> Value = ReadValue(Cooked, Fact, Input, Target);
		if (!Value && Rejection == EUtilityRejection::None)
		{
			Rejection = EUtilityRejection::MissingFact;
		}
		const FUtilityValue ScoreInput = Value ? static_cast<FUtilityValue>(*Value) : std::numeric_limits<FUtilityValue>::quiet_NaN();
		Values[ConsiderationCount] = ScoreInput;
		Considerations[ConsiderationCount++] = {ScoreInput, Spec.Minimum, Spec.Maximum, Spec.Samples};
	}
	FUtilityIndex Bucket = 0;
	const std::span<const FUtilityProfileBucket> Rules = Cooked.GetBuckets();
	while (Rules[Bucket].Id != Option.BucketId)
	{
		++Bucket;
	}
	const FUtilityTargetKey TargetKey = Target ? Target->Key : FUtilityTargetKey{};
	const FUtilityCandidateKey Key{Option.Id, TargetKey.Subject};
	const bool bOnCooldown = Rejection == EUtilityRejection::Cooldown;
	const bool bEligible = Rejection == EUtilityRejection::None || bOnCooldown;
	CandidateStates[RowCount] = {bEligible, bOnCooldown};
	Candidates[RowCount] = {Key, Bucket, bEligible, bOnCooldown, Weight,
		std::span{Considerations}.subspan(First, ConsiderationCount - First)};
	Rows[RowCount++] = {Key, TargetKey, Rejection};
}

std::optional<double> FUtilityRuntimeEvaluator::ReadValue(const FUtilityCookedProfile& Cooked,
	const FUtilityProfileFact& Fact, const FUtilityRuntimeInput& Input, const FUtilityRuntimeTarget* Target) noexcept
{
	const FUtilityIndex Index = static_cast<FUtilityIndex>(&Fact - Cooked.GetFacts().data());
	if (Fact.Source == EUtilityFactSource::SanitizedTarget)
	{
		return Target && Target->ValidThrough >= Input.Tick && Target->bHasValidFacts
			? Target->Facts.Read(Index) : std::nullopt;
	}
	return Input.Agent->Read(Index);
}
}
