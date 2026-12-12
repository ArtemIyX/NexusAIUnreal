#include "Utility/UtilityFixtureRunner.h"

#include "UtilityFixtureInputs.h"
#include "Utility/UtilityDecisionCapture.h"
#include "Utility/NexusUtilityProfile.h"

namespace Nexus::Utility
{
class FUtilityFixtureIdOrder
{
public:
	[[nodiscard]] bool operator()(const FNexusUtilityDecisionFixture& First, const FNexusUtilityDecisionFixture& Second) const
	{
		return First.Id < Second.Id;
	}
};

FUtilityFixtureResult FUtilityFixtureRunner::Run(const FUtilityRuntimeProfile& Profile,
	const FNexusUtilityDecisionFixture& Fixture)
{
	return RunInput(Profile, Fixture, true);
}

FUtilityFixtureResult FUtilityFixtureRunner::Preview(const FUtilityRuntimeProfile& Profile, const FNexusUtilityDecisionFixture& Input)
{
	return RunInput(Profile, Input, false);
}

FUtilityFixtureResult FUtilityFixtureRunner::RunInput(const FUtilityRuntimeProfile& Profile,
	const FNexusUtilityDecisionFixture& Fixture, bool bCheckExpectations)
{
	const FUtilityCookedProfile& Cooked = Profile.GetCooked();
	FUtilityFixtureResult Result;
	Result.FixtureId = Fixture.Id;
	Result.ProfileId = Cooked.GetSettings().Id;
	if (!IsInGameThread() || (bCheckExpectations && Fixture.Id <= 0))
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidFixture;
		return Result;
	}
	if (bCheckExpectations && !IsExpectationValid(Cooked, Fixture))
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidExpectation;
		return Result;
	}
	FUtilityFixtureInputs Resolved;
	Result.Outcome = BuildInputs(Profile, Fixture, Resolved, Result.Error, bCheckExpectations);
	if (Result.Outcome != EUtilityFixtureOutcome::Passed)
	{
		return Result;
	}

	const FUtilityRuntimeInput Input{.Agent = &Resolved.Agent, .Targets = std::span{Resolved.TargetStorage}.first(Resolved.TargetCount),
		.bHasTargetSnapshot = Fixture.bHasTargetFrame, .Tick = static_cast<FUtilityTick>(Fixture.Tick),
		.Seed = static_cast<std::uint64_t>(Fixture.Seed), .Current = Resolved.Current,
		.Entered = static_cast<FUtilityTick>(Fixture.EnteredTick),
		.Cooldowns = std::span{Resolved.CooldownStorage}.first(Resolved.CooldownCount)};
	EvaluateInput(Profile, Input, Result);
	if (bCheckExpectations && Result.Outcome == EUtilityFixtureOutcome::Passed)
	{
		Result.Outcome = CheckExpectations(Fixture, Result);
	}
	return Result;
}

FUtilityFixtureResult FUtilityFixtureRunner::Replay(const FUtilityDecisionCapture& Capture)
{
	FUtilityFixtureResult Result;
	if (!IsInGameThread() || !Capture.Profile || Capture.TargetCount > Capture.Targets.size()
		|| Capture.CooldownCount > Capture.Cooldowns.size())
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidFixture;
		return Result;
	}
	Result.ProfileId = Capture.Profile->GetCooked().GetSettings().Id;
	EvaluateInput(*Capture.Profile, Capture.MakeInput(), Result);
	return Result;
}

void FUtilityFixtureRunner::EvaluateInput(const FUtilityRuntimeProfile& Profile,
	const FUtilityRuntimeInput& Input, FUtilityFixtureResult& Result)
{
	Result.Error = Evaluator.Evaluate(Profile, Input, Result.Decision, true);
	if (Result.Error || Evaluator.GetRows().size() != Evaluator.GetDiagnostics().size())
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return;
	}
	CollectRows(Profile.GetCooked(), Result, Evaluator.GetRows(), Evaluator.GetDiagnostics());
}

FUtilityFixtureReport FUtilityFixtureRunner::RunSet(const UNexusUtilityFixtureSet& Set)
{
	FUtilityFixtureReport Report;
	Report.SetId = Set.SetId;
	if (!IsInGameThread() || Set.SetId <= 0 || Set.Fixtures.IsEmpty() || Set.Fixtures.Num() > MaxFixtures)
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidSet;
		return Report;
	}
	UNexusUtilityProfile* Asset = Set.Profile.LoadSynchronous();
	if (!IsValid(Asset))
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return Report;
	}
	FUtilityRuntimeProfileLease Profile;
	Report.Error = Asset->CookAuthoring(Profile);
	if (Report.Error || !Profile)
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return Report;
	}
	Report.ProfileId = Profile->GetCooked().GetSettings().Id;
	TArray<const FNexusUtilityDecisionFixture*> Sorted;
	Sorted.Reserve(Set.Fixtures.Num());
	for (const FNexusUtilityDecisionFixture& Fixture : Set.Fixtures)
	{
		Sorted.Add(&Fixture);
	}
	Sorted.Sort(FUtilityFixtureIdOrder{});
	for (int32 Index = 1; Index < Sorted.Num(); ++Index)
	{
		if (Sorted[Index - 1]->Id == Sorted[Index]->Id)
		{
			Report.Outcome = EUtilityFixtureOutcome::InvalidSet;
			return Report;
		}
	}
	Report.Fixtures.Reserve(Sorted.Num());
	for (const FNexusUtilityDecisionFixture* Fixture : Sorted)
	{
		FUtilityFixtureResult Result = Run(*Profile, *Fixture);
		if (IsInvalid(Result.Outcome) || Report.Outcome == EUtilityFixtureOutcome::Passed)
		{
			Report.Outcome = Result.Outcome;
		}
		Report.Fixtures.Add(MoveTemp(Result));
	}
	return Report;
}
}
