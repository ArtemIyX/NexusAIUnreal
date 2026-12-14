#include "Utility/UtilityRuntimeEvaluator.h"

#include "Utility/Profile/UtilityProfileChoice.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "Utility/UtilityEvaluator.h"

namespace Nexus::Utility
{
FUtilityProfileError FUtilityRuntimeEvaluator::Evaluate(const FUtilityRuntimeProfile& Profile,
	const FUtilityRuntimeInput& Input, FUtilityRuntimeResult& Out, bool bExplain) noexcept
{
	const FUtilityCookedProfile& Cooked = Profile.GetCooked();
	if (const FUtilityProfileError Error = CheckInput(Cooked, Input))
	{
		return Error;
	}
	RowCount = 0;
	ConsiderationCount = 0;
	DiagnosticCount = 0;
	const std::span<const FUtilityProfileBucket> Rules = Cooked.GetBuckets();
	for (FUtilityIndex Index = 0; Index < Rules.size(); ++Index)
	{
		Buckets[Index] = {Rules[Index].Rank, Rules[Index].Threshold};
	}
	if (const FUtilityProfileError Error = BuildRows(Profile, Input))
	{
		return Error;
	}
	const FUtilityProfileSettings& Settings = Cooked.GetSettings();
	const bool bNeedsScores = bExplain || Settings.Selection == EUtilitySelectionMode::WeightedTopN;
	DiagnosticCount = bNeedsScores ? RowCount : 0;
	const FUtilityRequest Request{std::span{Buckets}.first(Rules.size()), std::span{Candidates}.first(RowCount),
		ResolveCommitment(Cooked, Input), std::span{Diagnostics}.first(DiagnosticCount)};
	FUtilityRuntimeResult Candidate;
	const FUtilityPreparedProfile* Prepared = Profile.GetStaticEvaluator();
	const FUtilityPreparedInput PreparedInput{std::span{CandidateStates}.first(RowCount),
		std::span{Values}.first(ConsiderationCount), Request.Commitment, Request.Diagnostics};
	const FUtilityResult Ranked = Prepared ? Prepared->Evaluate(PreparedInput) : FUtilityEvaluator::Evaluate(Request);
	Candidate.Evaluation = FUtilityProfileChoice::Select(Request, Settings, Input.Seed, Ranked);
	if (Candidate.Evaluation.Status == EUtilityResultStatus::InvalidRequest)
	{
		return {EUtilityProfileStatus::InvalidOption};
	}
	if (Candidate.Evaluation.Selection)
	{
		for (const FUtilityRuntimeRow& Row : GetRows())
		{
			if (Row.Key == Candidate.Evaluation.Selection->Key)
			{
				Candidate.Target = Row.Target;
				break;
			}
		}
	}
	Out = Candidate;
	return {};
}

FUtilityProfileError FUtilityRuntimeEvaluator::CheckInput(const FUtilityCookedProfile& Cooked,
	const FUtilityRuntimeInput& Input) const
{
	if (!Input.Agent || Input.Agent->GetSchemaFingerprint() != Cooked.GetSchemaFingerprint())
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (Input.Targets.size() > MaxTargets || Input.Cooldowns.size() > FUtilityProfileLimits::MaxOptions)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	FUtilitySubjectId Previous = 0;
	for (const FUtilityRuntimeTarget& Target : Input.Targets)
	{
		if (Target.Key.Subject <= Previous || Target.Key.Generation == 0)
		{
			return {EUtilityProfileStatus::InvalidFact, Target.Key.Subject};
		}
		if (Target.ValidThrough >= Input.Tick && Target.bHasValidFacts
			&& Target.Facts.GetSchemaFingerprint() != Cooked.GetSchemaFingerprint())
		{
			return {EUtilityProfileStatus::InvalidLayout, Target.Key.Subject};
		}
		Previous = Target.Key.Subject;
	}
	return {};
}

std::optional<FUtilityCommitment> FUtilityRuntimeEvaluator::ResolveCommitment(const FUtilityCookedProfile& Cooked,
	const FUtilityRuntimeInput& Input) const noexcept
{
	const FUtilityProfileOption* Option = Cooked.FindOption(Input.Current.Option);
	if (!Option || Input.Entered > Input.Tick)
	{
		return std::nullopt;
	}
	for (const FUtilityRuntimeRow& Row : GetRows())
	{
		if (Row.Key.OptionId == Input.Current.Option && Row.Target == Input.Current.Target)
		{
			return FUtilityCommitment{Row.Key, Input.Tick - Input.Entered, Option->MinimumTicks, Option->Inertia,
				Cooked.GetSettings().SwitchMargin};
		}
	}
	return std::nullopt;
}
}
