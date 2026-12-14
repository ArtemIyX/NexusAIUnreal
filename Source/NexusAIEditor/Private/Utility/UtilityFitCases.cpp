#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureRunner.h"
#include "Utility/NexusUtilityProfile.h"
#include <algorithm>
#include <limits>

namespace Nexus::Utility
{
class FUtilityFitCaseOrder
{
public:
	[[nodiscard]] bool operator()(const FUtilityFitCase& First, const FUtilityFitCase& Second) const
	{
		return First.SetId != Second.SetId ? First.SetId < Second.SetId : First.Fixture->Id < Second.Fixture->Id;
	}
};

EUtilityFitReason FUtilityFitModel::CollectCases(const UNexusUtilityProfile& Profile,
	TConstArrayView<const UNexusUtilityFixtureSet*> Sets, TArray<FUtilityFitCase>& Cases)
{
	if (Sets.IsEmpty() || Sets.Num() > FUtilityWeightFitter::MaxSets)
	{
		return Sets.IsEmpty() ? EUtilityFitReason::InvalidSet : EUtilityFitReason::WorkLimit;
	}
	for (const UNexusUtilityFixtureSet* Set : Sets)
	{
		if (!IsValid(Set) || Set->SetId <= 0 || Set->Profile.Get() != &Profile || Set->Fixtures.IsEmpty())
		{
			return EUtilityFitReason::InvalidSet;
		}
		if (Set->Fixtures.Num() > FUtilityWeightFitter::MaxScenarios - Cases.Num())
		{
			return EUtilityFitReason::WorkLimit;
		}
		for (const FNexusUtilityDecisionFixture& Fixture : Set->Fixtures)
		{
			Cases.Add({Set->SetId, &Fixture});
		}
	}
	for (int32 Index = 1; Index < Sets.Num(); ++Index)
	{
		for (int32 Previous = 0; Previous < Index; ++Previous)
		{
			if (Sets[Index]->SetId == Sets[Previous]->SetId)
			{
				return EUtilityFitReason::InvalidSet;
			}
		}
	}
	Cases.Sort(FUtilityFitCaseOrder{});
	for (int32 Index = 1; Index < Cases.Num(); ++Index)
	{
		if (Cases[Index].SetId == Cases[Index - 1].SetId && Cases[Index].Fixture->Id == Cases[Index - 1].Fixture->Id)
		{
			return EUtilityFitReason::InvalidFixture;
		}
	}
	return EUtilityFitReason::None;
}

FUtilityProfileError FUtilityFitModel::CookProbes(const FUtilityCookedProfile& Source, FUtilityFitProbes& Out)
{
	if (const FUtilityProfileError Error = CookWeights(Source, {}, Out.Unit, true))
	{
		return Error;
	}
	TArray<FUtilityFitWeight> Minimum;
	TArray<FUtilityFitWeight> Maximum;
	Minimum.Reserve(static_cast<int32>(Source.GetOptions().size()));
	Maximum.Reserve(static_cast<int32>(Source.GetOptions().size()));
	for (const FUtilityProfileOption& Option : Source.GetOptions())
	{
		Minimum.Add({Option.Id, Option.Weight, GetMinimum(Source, Option)});
		Maximum.Add({Option.Id, Option.Weight, GetMaximum(Option)});
	}
	if (const FUtilityProfileError Error = CookWeights(Source, Minimum, Out.Minimum))
	{
		return Error;
	}
	return CookWeights(Source, Maximum, Out.Maximum);
}

float FUtilityFitModel::GetMinimum(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option)
{
	const float Minimum = Option.bIsWeightLocked ? Option.Weight : Option.MinWeight;
	return Option.Id == Profile.GetSettings().FallbackOptionId
		? std::max(Minimum, std::numeric_limits<float>::denorm_min()) : Minimum;
}

float FUtilityFitModel::GetMaximum(const FUtilityProfileOption& Option)
{
	return Option.bIsWeightLocked ? Option.Weight : Option.MaxWeight;
}

FUtilityProfileError FUtilityFitModel::CookWeights(const FUtilityCookedProfile& Source,
	TConstArrayView<FUtilityFitWeight> Weights, FUtilityRuntimeProfileLease& Out, bool bUnit)
{
	TArray<FUtilityProfileOption> Options;
	Options.Reserve(static_cast<int32>(Source.GetOptions().size()));
	for (const FUtilityProfileOption& SourceOption : Source.GetOptions())
	{
		FUtilityProfileOption& Option = Options.Add_GetRef(SourceOption);
		if (bUnit)
		{
			Option.Weight = 1.0F;
			Option.MinWeight = 0.0F;
			Option.MaxWeight = 1.0F;
		}
		else
		{
			const int32 Index = Options.Num() - 1;
			if (!Weights.IsValidIndex(Index) || Weights[Index].OptionId != Option.Id
				|| Option.Weight != Weights[Index].Before
				|| (Option.bIsWeightLocked && Option.Weight != Weights[Index].Proposed))
			{
				return {EUtilityProfileStatus::InvalidOption, Option.Id};
			}
			Option.Weight = Weights[Index].Proposed;
		}
	}
	const FUtilityProfileDefinition Definition{Source.GetSettings(), Source.GetFacts(), Source.GetBuckets(),
		{Options.GetData(), static_cast<FUtilityIndex>(Options.Num())}};
	return FUtilityRuntimeProfile::Cook(Definition, Out);
}

bool FUtilityFitModel::Verify(FUtilityFixtureRunner& Runner, const FUtilityRuntimeProfile& Profile,
	TConstArrayView<FUtilityFitCase> Cases, TArray<FUtilityFitScenario>& Scenarios)
{
	Scenarios.Reset(Cases.Num());
	bool bAllPassed = true;
	for (const FUtilityFitCase& Case : Cases)
	{
		const FUtilityFixtureResult Result = Runner.Run(Profile, *Case.Fixture);
		bAllPassed &= Result.Outcome == EUtilityFixtureOutcome::Passed;
		FUtilityFitScenario& Report = Scenarios.Add_GetRef(Describe(Case, Result));
		DescribeWinnerMargin(Case, Result, Report);
		if (Result.Outcome != EUtilityFixtureOutcome::Passed)
		{
			Report.Reason = Result.Outcome == EUtilityFixtureOutcome::Margin || Result.Outcome == EUtilityFixtureOutcome::Tie
				|| Result.Outcome == EUtilityFixtureOutcome::OrderMismatch ? EUtilityFitReason::ScoreMargin : EUtilityFitReason::RuntimeVerification;
		}
	}
	return bAllPassed;
}

FUtilityFitScenario FUtilityFitModel::Describe(const FUtilityFitCase& Case, const FUtilityFixtureResult& Result)
{
	return {Case.SetId, Case.Fixture->Id, Result.Outcome, EUtilityFitReason::None, EUtilityRejection::None,
		Result.Leading, Result.Following, Result.SmallestMargin};
}

void FUtilityFitModel::DescribeWinnerMargin(const FUtilityFitCase& Case, const FUtilityFixtureResult& Result,
	FUtilityFitScenario& Out)
{
	if (Out.SmallestMargin || !Case.Fixture->ExpectedOrder.IsEmpty() || Case.Fixture->MinimumRelativeMargin != 0.0)
	{
		return;
	}
	const FUtilityFixtureRow* Leader = FindRow(Result, ToKey(Case.Fixture->ExpectedWinner));
	if (!Leader || !IsQualified(*Leader))
	{
		return;
	}
	for (int32 Index : Result.RankOrder)
	{
		const FUtilityFixtureRow& Rival = Result.Rows[Index];
		if (Rival.Rank == Leader->Rank && Rival.Input.Key != Leader->Input.Key)
		{
			const double Trailing = Rival.Evaluation.Scores->Adjusted;
			Out.SmallestMargin = (Leader->Evaluation.Scores->Adjusted - Trailing) / Trailing;
			Out.Leading = Leader->Input.Key;
			Out.Following = Rival.Input.Key;
			return;
		}
	}
}

FUtilityCandidateKey FUtilityFitModel::ToKey(const FNexusUtilityFixtureChoice& Choice)
{
	return {static_cast<FUtilityOptionId>(Choice.OptionId), static_cast<FUtilitySubjectId>(Choice.SubjectId)};
}
}
